#include "InputHub.h"

#include "EmuCore.h"
#include "LatencyProbe.h"
#include "Settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QFileInfo>

#include <algorithm>
#include <cstdio>

#include <SDL3/SDL.h>

#include <windows.h>

namespace {

qint64 NowMs() { return QDateTime::currentMSecsSinceEpoch(); }

// tests (MKA_INPUT_LOG=1): what this app made of a controller's button, printed with the program's name (the
// launcher and the game's process both see every controller)
void InputLog(const QString& what)
{
    static const bool on = qEnvironmentVariableIsSet("MKA_INPUT_LOG");
    if (!on)
        return;
    static const QString who = QFileInfo(QCoreApplication::applicationFilePath()).completeBaseName();
    fprintf(stdout, "input %s: %s\n", qPrintable(who), qPrintable(what));
    fflush(stdout);
}

// what a controller gives the games under one player's controls (Controls.h; by default the arcade layout: the face
// buttons are the four attacks, west high punch, south low punch, north high kick, east low kick, the triggers block
// and the shoulders run (MK3, UMK3)). The directions are always the d-pad and the left stick. A trigger gives its
// action for as long as it is held: pressed past a third of its travel, let go below a fifth, so a finger resting
// near the point can't flicker. That is kept for each action a trigger is on (triggerHeld has those actions' bits),
// over both triggers when an action has both
uint16_t PadBits(SDL_Gamepad* g, const controls::Player& c, uint16_t& triggerHeld)
{
    uint16_t b = 0;
    auto btn = [&](SDL_GamepadButton x) { return SDL_GetGamepadButton(g, x); };
    if (btn(SDL_GAMEPAD_BUTTON_DPAD_UP))
        b |= pad::Up;
    if (btn(SDL_GAMEPAD_BUTTON_DPAD_DOWN))
        b |= pad::Down;
    if (btn(SDL_GAMEPAD_BUTTON_DPAD_LEFT))
        b |= pad::Left;
    if (btn(SDL_GAMEPAD_BUTTON_DPAD_RIGHT))
        b |= pad::Right;
    const int lx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX);
    const int ly = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY);
    const int dead = 16000;
    if (lx < -dead)
        b |= pad::Left;
    if (lx > dead)
        b |= pad::Right;
    if (ly < -dead)
        b |= pad::Up;
    if (ly > dead)
        b |= pad::Down;
    const int left = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    const int right = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    for (int a = 0; a < controls::kActions; a++) {
        const uint32_t in = c.pad[a];
        const uint16_t bit = controls::ActionBit(a);
        bool down = false;
        for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT && !down; i++)
            down = (in & (1u << i)) && btn(SDL_GamepadButton(i));
        const bool leftOn = in & (1u << controls::kLeftTrigger), rightOn = in & (1u << controls::kRightTrigger);
        if (leftOn || rightOn) {
            const int trigger = std::max(leftOn ? left : 0, rightOn ? right : 0);
            const bool held = trigger > ((triggerHeld & bit) ? 6500 : 11000);
            triggerHeld = held ? uint16_t(triggerHeld | bit) : uint16_t(triggerHeld & ~bit);
            down = down || held;
        } else {
            triggerHeld &= ~bit;
        }
        if (down)
            b |= bit;
    }
    return b;
}

}  // namespace

InputHub::InputHub(QObject* parent) : QObject(parent)
{
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    ok_ = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    if (!ok_)
        qWarning() << "SDL gamepads:" << SDL_GetError();
    for (int p = 0; p < 2; p++)
        controls_[p] = Settings::instance() ? Settings::instance()->playerControls(p) : controls::Defaults(p);
    connect(&timer_, &QTimer::timeout, this, &InputHub::poll);
    timer_.setTimerType(Qt::PreciseTimer);
    timer_.start(2);
}

InputHub::~InputHub()
{
    for (auto& p : open_)
        SDL_CloseGamepad(p.pad);
    open_.clear();
    if (ok_)
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

void InputHub::openPad(uint32_t id)
{
    for (auto& p : open_)
        if (p.id == id)
            return;
    SDL_Gamepad* g = SDL_OpenGamepad(id);
    if (!g)
        return;
    Pad p;
    p.id = id;
    p.pad = g;
    const char* n = SDL_GetGamepadName(g);
    p.name = n ? QString::fromUtf8(n) : QStringLiteral("Controller");
    p.type = int(SDL_GetGamepadType(g));
    {
        std::lock_guard<std::mutex> lock(padLock_);
        open_.push_back(p);
    }
    emit padsChanged();
    emit bindingsChanged();  // their labels are the controllers'
}

void InputHub::closePad(uint32_t id)
{
    for (auto it = open_.begin(); it != open_.end(); ++it) {
        if (it->id == id) {
            {
                std::lock_guard<std::mutex> lock(padLock_);
                SDL_CloseGamepad(it->pad);
                open_.erase(it);
            }
            emit padsChanged();
            emit bindingsChanged();
            return;
        }
    }
}

QStringList InputHub::padNames() const
{
    QStringList l;
    for (auto& p : open_)
        l << p.name;
    return l;
}

QString InputHub::glyphs() const
{
    if (open_.empty())
        return QStringLiteral("keyboard");
    switch (open_.front().type) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
        return QStringLiteral("playstation");
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return QStringLiteral("switch");
    default:
        return QStringLiteral("xbox");
    }
}

void InputHub::setGameMode(bool on)
{
    if (gameMode_ == on)
        return;
    if (on)
        stopListening();
    gameMode_ = on;
    gameModeOn_ = on;
    heldNav_.clear();
    keyboard_ = 0;
    keysDown_.clear();
    {
        // a button held as the game takes the controllers (the A or B that closed the pause menu) stays out of the
        // game until it is let go: on a select screen one frame of it picked the fighter under the cursor. The stick
        // is free
        constexpr uint16_t kStick = pad::Up | pad::Down | pad::Left | pad::Right;
        std::lock_guard<std::mutex> lock(padLock_);
        for (size_t i = 0; i < 2; i++)
            latched_[i] = on && i < open_.size()
                              ? uint16_t(PadBits(open_[i].pad, controls_[i], open_[i].triggerHeld) & ~kStick) : 0;
    }
    updatePads();
    emit gameModeChanged();
}

void InputHub::setControllersOn(bool on)
{
    if (controllersOn_.load() == on)
        return;
    {
        std::lock_guard<std::mutex> lock(padLock_);
        controllersOn_ = on;
    }
    heldNav_.clear();
    stickDir_[0] = stickDir_[1] = 0;
    if (!on && listen_.active)
        stopListening();
    updatePads();
    emit controllersOnChanged();
}

void InputHub::setInFrontOnly(bool on)
{
    if (inFrontOnly_.load() == on)
        return;
    inFrontOnly_ = on;
    updatePads();
    emit inFrontOnlyChanged();
}

// this program's window is the one in front (Windows' foreground window, not only the active one of this program's
// thread: two programs can each have an active window, only one is in front)
static bool InFront()
{
    // tests on a hidden desktop (no foreground window there): MKA_TEST_FRONT=1 says this program is the one in front
    static const bool forced = qEnvironmentVariableIsSet("MKA_TEST_FRONT");
    if (forced)
        return true;
    const HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg)
        GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

bool InputHub::padsHere() const { return controllersOn_.load() && (!inFrontOnly_.load() || InFront()); }

bool InputHub::anyHeld()
{
    constexpr uint16_t kStick = pad::Up | pad::Down | pad::Left | pad::Right;
    if (padsHere()) {
        std::lock_guard<std::mutex> lock(padLock_);
        for (size_t i = 0; i < open_.size() && i < 2; i++)
            if (PadBits(open_[i].pad, controls_[i], open_[i].triggerHeld) & ~kStick)
                return true;
    }
    for (int key : std::as_const(heldKeys_)) {
        if (controls::KeyDirection(key))
            continue;
        switch (key) {
        case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Space: case Qt::Key_Escape: case Qt::Key_Backspace:
        case Qt::Key_Tab: case Qt::Key_PageUp: case Qt::Key_PageDown:
            return true;
        default:
            if (keyBits(key) || key == Qt::Key_J || key == Qt::Key_K || key == Qt::Key_U || key == Qt::Key_Q ||
                key == Qt::Key_E)
                return true;
        }
    }
    return false;
}

void InputHub::clearKeys()
{
    keysDown_.clear();
    heldKeys_.clear();
    keyboard_ = 0;
    updatePads();
}

void InputHub::navPress(const QString& action)
{
    if (gameMode_ || listen_.active || !padsHere())
        return;
    if (action == QLatin1String("back")) {
        const qint64 now = NowMs();
        backRepeat_ = backDown_ && now - backAt_ < 1500;
        backDown_ = true;
        backAt_ = now;
    }
    InputLog(QStringLiteral("nav ") + action);
    emit nav(action);
    backRepeat_ = false;
}

void InputHub::rumble(int player, int ms)
{
    if (player >= 0 && player < int(open_.size()))
        SDL_RumbleGamepad(open_[player].pad, 0x6000, 0x9000, Uint32(ms));
}

uint16_t InputHub::keyBits(int key) const
{
    // the arrows and WASD are the directions, the rest is player 1's controls (the keypad's Enter is Enter)
    if (const uint16_t d = controls::KeyDirection(key))
        return d;
    const int k = key == Qt::Key_Enter ? int(Qt::Key_Return) : key;
    uint16_t b = 0;
    for (int a = 0; a < controls::kActions; a++)
        if (controls_[0].keys[a].contains(k))
            b |= controls::ActionBit(a);
    return b;
}

bool InputHub::keyEvent(int key, bool pressed, bool autoRepeat)
{
    if (pressed)
        heldKeys_.insert(key);
    else
        heldKeys_.remove(key);
    if (listen_.active) {  // the next key is for the action being remapped
        if (pressed && !autoRepeat)
            heardKey(key);
        return true;
    }
    if (gameMode_) {
        if (key == Qt::Key_Escape) {
            if (pressed && !autoRepeat)
                emit pauseRequested();
            return true;
        }
        if (!keyBits(key))
            return false;
        // a key held as the game took over (Enter, Space) is the game's once pressed again; a repeat is the same press
        if (pressed && !autoRepeat) {
            if (!keysDown_.contains(key))
                keysDown_ << key;
        } else if (!pressed) {
            keysDown_.removeAll(key);
        }
        uint16_t held = 0;
        for (int k : keysDown_)
            held |= keyBits(k);
        keyboard_ = held;
        updatePads();
        return true;
    }
    QString a;
    if (!pressed) {  // only the key that goes "back" matters let go
        if (key == Qt::Key_Escape || key == Qt::Key_Backspace || key == Qt::Key_K) {
            backDown_ = false;
            emit navReleased(QStringLiteral("back"));
        }
        return false;
    }
    switch (key) {
    case Qt::Key_Up: case Qt::Key_W: a = QStringLiteral("up"); break;
    case Qt::Key_Down: case Qt::Key_S: a = QStringLiteral("down"); break;
    case Qt::Key_Left: case Qt::Key_A: a = QStringLiteral("left"); break;
    case Qt::Key_Right: case Qt::Key_D: a = QStringLiteral("right"); break;
    case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Space: case Qt::Key_J: a = QStringLiteral("accept"); break;
    case Qt::Key_Escape: case Qt::Key_Backspace: case Qt::Key_K: a = QStringLiteral("back"); break;
    case Qt::Key_Tab: case Qt::Key_U: a = QStringLiteral("option"); break;
    case Qt::Key_Q: case Qt::Key_PageUp: a = QStringLiteral("tabLeft"); break;
    case Qt::Key_E: case Qt::Key_PageDown: a = QStringLiteral("tabRight"); break;
    default: return false;
    }
    navPress(a);
    return true;
}

void InputHub::updatePads()
{
    std::lock_guard<std::mutex> lock(padLock_);
    makePads();
}

void InputHub::refreshPads()
{
    if (!ok_ || !gameModeOn_.load())
        return;
    SDL_UpdateJoysticks();
    std::lock_guard<std::mutex> lock(padLock_);
    makePads();
}

void InputHub::makePads()
{
    uint16_t p[2] = {keyboard_.load(), 0};
    // the controllers come to this program (a game took them, or they came back to the launcher): a button held then
    // is not this program's until let go (the A that started a game in the launcher, the one that ended it there)
    const bool here = padsHere();
    if (here && !padsWereHere_) {
        constexpr uint16_t kStick = pad::Up | pad::Down | pad::Left | pad::Right;
        for (size_t i = 0; i < 2; i++)
            latched_[i] = i < open_.size() ? uint16_t(PadBits(open_[i].pad, controls_[i], open_[i].triggerHeld) & ~kStick) : 0;
    }
    padsWereHere_ = here;
    if (here) {
        for (size_t i = 0; i < open_.size() && i < 2; i++) {
            const uint16_t b = PadBits(open_[i].pad, controls_[i], open_[i].triggerHeld);
            latched_[i] &= b;  // let go: the game's again
            p[i] |= uint16_t(b & ~latched_[i]);
        }
    }
    if (!gameModeOn_.load())
        p[0] = p[1] = 0;  // the menus have the controllers (an online game runs on under its pause menu)
    if (p[0] != pads_[0].load() || p[1] != pads_[1].load())
        InputLog(QStringLiteral("game pads %1 %2").arg(p[0], 4, 16, QLatin1Char('0')).arg(p[1], 4, 16, QLatin1Char('0')));
    pads_[0].store(p[0]);
    pads_[1].store(p[1]);
    if (LatencyProbe* probe = LatencyProbe::instance())
        probe->padsSeen(p[0]);
}

void InputHub::poll()
{
    if (!ok_)
        return;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_EVENT_GAMEPAD_ADDED:
            openPad(e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            closePad(e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
            if (!padsHere()) {
                InputLog(QStringLiteral("button %1 ignored (the controllers are the other app's)").arg(e.gbutton.button));
                break;  // the other app's (the launcher's or the game's)
            }
            if (gameMode_)
                InputLog(QStringLiteral("button %1 to the game").arg(e.gbutton.button));
            if (listen_.active) {  // nothing steers the menus while a press is waited for
                heardButton(padIndex(e.gbutton.which), e.gbutton.button, true);
                break;
            }
            if (gameMode_) {
                if (e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK || e.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE)
                    emit pauseRequested();
                break;
            }
            QString a;
            switch (e.gbutton.button) {
            case SDL_GAMEPAD_BUTTON_DPAD_UP: a = QStringLiteral("up"); break;
            case SDL_GAMEPAD_BUTTON_DPAD_DOWN: a = QStringLiteral("down"); break;
            case SDL_GAMEPAD_BUTTON_DPAD_LEFT: a = QStringLiteral("left"); break;
            case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: a = QStringLiteral("right"); break;
            case SDL_GAMEPAD_BUTTON_SOUTH: a = QStringLiteral("accept"); break;
            case SDL_GAMEPAD_BUTTON_EAST: case SDL_GAMEPAD_BUTTON_BACK: a = QStringLiteral("back"); break;
            case SDL_GAMEPAD_BUTTON_NORTH: a = QStringLiteral("option"); break;
            case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: a = QStringLiteral("tabLeft"); break;
            case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: a = QStringLiteral("tabRight"); break;
            case SDL_GAMEPAD_BUTTON_START: a = QStringLiteral("start"); break;
            default: break;
            }
            if (!a.isEmpty()) {
                navPress(a);
                if (a == QLatin1String("up") || a == QLatin1String("down") || a == QLatin1String("left") ||
                    a == QLatin1String("right")) {
                    heldNav_ = a;
                    heldSince_ = lastRepeat_ = NowMs();
                }
            }
            break;
        }
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            if (!padsHere())
                break;
            if (e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST || e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) {
                backDown_ = false;
                emit navReleased(QStringLiteral("back"));
            }
            heldNav_.clear();
            if (listen_.active)
                heardButton(padIndex(e.gbutton.which), e.gbutton.button, false);
            break;
        default:
            break;
        }
    }

    updatePads();
    if (listen_.active)
        pollListening();

    if (gameMode_ || open_.empty() || listen_.active || !padsHere())
        return;
    // the first controller's left stick steers the menus too, with the same repeat as a held d-pad
    const int lx = SDL_GetGamepadAxis(open_.front().pad, SDL_GAMEPAD_AXIS_LEFTX);
    const int ly = SDL_GetGamepadAxis(open_.front().pad, SDL_GAMEPAD_AXIS_LEFTY);
    const int sx = lx < -20000 ? -1 : lx > 20000 ? 1 : 0;
    const int sy = ly < -20000 ? -1 : ly > 20000 ? 1 : 0;
    if (sx != stickDir_[0] || sy != stickDir_[1]) {
        stickDir_[0] = sx;
        stickDir_[1] = sy;
        QString a = sy < 0 ? QStringLiteral("up") : sy > 0 ? QStringLiteral("down")
                    : sx < 0 ? QStringLiteral("left") : sx > 0 ? QStringLiteral("right") : QString();
        if (!a.isEmpty()) {
            navPress(a);
            heldNav_ = a;
            heldSince_ = lastRepeat_ = NowMs();
        } else {
            heldNav_.clear();
        }
    }
    if (!heldNav_.isEmpty()) {
        const qint64 now = NowMs();
        if (now - heldSince_ > 380 && now - lastRepeat_ > 95) {
            lastRepeat_ = now;
            navPress(heldNav_);
        }
    }
}

int InputHub::padIndex(uint32_t id) const
{
    for (size_t i = 0; i < open_.size(); i++)
        if (open_[i].id == id)
            return int(i);
    return -1;
}

// the controller a player's presses come from: theirs, or for player 2 with only one controller on the PC, that one
int InputHub::listenPad(int player) const
{
    if (player >= 0 && player < int(open_.size()))
        return player;
    return player == 1 && open_.size() == 1 ? 0 : -1;
}

SDL_Gamepad* InputHub::labelPad(int player) const
{
    const int i = listenPad(player);
    return i >= 0 ? open_[i].pad : open_.empty() ? nullptr : open_.front().pad;
}

QVariantList InputHub::bindings() const
{
    QVariantList players;
    for (int p = 0; p < 2; p++) {
        QVariantList actions;
        for (int a = 0; a < controls::kActions; a++) {
            QStringList pads, keys;
            for (int in = 0; in < controls::kInputs; in++)
                if (controls_[p].pad[a] & (1u << in))
                    pads << controls::InputLabel(in, labelPad(p));
            if (p == 0)
                for (int k : controls_[p].keys[a])
                    keys << controls::KeyLabel(k);
            actions << QVariantMap{{QStringLiteral("name"), controls::ActionName(a)},
                                   {QStringLiteral("pad"), pads},
                                   {QStringLiteral("keys"), keys}};
        }
        players << QVariant(actions);
    }
    return players;
}

void InputHub::saveControls(int player)
{
    if (Settings* s = Settings::instance())
        s->setPlayerControls(player, controls_[player]);
    for (auto& p : open_)
        p.triggerHeld = 0;
    emit bindingsChanged();
}

void InputHub::reloadControls()
{
    Settings* s = Settings::instance();
    if (!s)
        return;
    {
        std::lock_guard<std::mutex> lock(padLock_);
        for (int p = 0; p < 2; p++)
            controls_[p] = s->playerControls(p);
        for (auto& p : open_)
            p.triggerHeld = 0;
    }
    emit bindingsChanged();
}

void InputHub::resetBindings(int player)
{
    if (player < 0 || player > 1)
        return;
    controls_[player] = controls::Defaults(player);
    saveControls(player);
}

bool InputHub::listen(int player, int action)
{
    if (player < 0 || player > 1 || action < 0 || action >= controls::kActions || gameMode_)
        return false;
    if (player == 1 && listenPad(1) < 0) {
        note(QStringLiteral("Player 2 needs a controller to press"));
        return false;
    }
    listen_ = Listen();
    listen_.active = true;
    listen_.player = player;
    listen_.action = action;
    listen_.until = NowMs() + kListenMs;
    // triggers already down when it starts are not the press
    for (auto& p : open_) {
        p.triggerDown[0] = SDL_GetGamepadAxis(p.pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 6500;
        p.triggerDown[1] = SDL_GetGamepadAxis(p.pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 6500;
    }
    heldNav_.clear();
    emit listeningChanged();
    return true;
}

void InputHub::stopListening()
{
    if (listen_.active)
        endListening(QString());
}

void InputHub::note(const QString& why)
{
    listen_.note = why;
    if (listen_.active)
        listen_.until = NowMs() + kListenMs;
    emit listeningChanged();
}

void InputHub::endListening(const QString& result)
{
    listen_ = Listen();
    emit listeningChanged();
    emit listened(result);
}

// a press on controller index (a button, or a trigger as controls:: kLeftTrigger or kRightTrigger); B (east) is
// the cancel button and also an input, so a tap cancels and holding it for 0.8 s gives it to the action
void InputHub::heardButton(int index, int button, bool down)
{
    if (index < 0)
        return;
    const bool mine = index == listenPad(listen_.player);
    if (button == SDL_GAMEPAD_BUTTON_BACK && down) {
        endListening(QString());
        return;
    }
    if (button == SDL_GAMEPAD_BUTTON_EAST) {
        if (down && !mine) {
            endListening(QString());
        } else if (down) {
            listen_.eastAt = NowMs();
            listen_.eastPad = index;
            listen_.until = listen_.eastAt + kListenMs;
        } else if (listen_.eastAt && index == listen_.eastPad) {  // let go before it counted
            endListening(QString());
        }
        return;
    }
    if (down && mine)
        heardPad(button);
}

void InputHub::pollListening()
{
    const qint64 now = NowMs();
    if (listen_.eastAt) {
        listen_.until = now + kListenMs;
        if (now - listen_.eastAt >= 800) {
            const int i = listen_.eastPad;
            listen_.eastAt = 0;
            if (i >= 0 && i < int(open_.size()) && SDL_GetGamepadButton(open_[i].pad, SDL_GAMEPAD_BUTTON_EAST))
                heardPad(SDL_GAMEPAD_BUTTON_EAST);
            if (!listen_.active)
                return;
        }
    }
    if (now > listen_.until) {
        endListening(QString());
        return;
    }
    // the triggers, as buttons (pressed past a third of their travel, let go below a fifth)
    const int mine = listenPad(listen_.player);
    for (int i = 0; i < int(open_.size()); i++) {
        Pad& p = open_[i];
        const SDL_GamepadAxis axes[2] = {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
        for (int t = 0; t < 2; t++) {
            const int v = SDL_GetGamepadAxis(p.pad, axes[t]);
            const bool was = p.triggerDown[t];
            p.triggerDown[t] = v > (was ? 6500 : 11000);
            if (p.triggerDown[t] && !was && i == mine) {
                heardPad(t == 0 ? controls::kLeftTrigger : controls::kRightTrigger);
                if (!listen_.active)
                    return;
            }
        }
    }
}

void InputHub::heardPad(int input)
{
    const int p = listen_.player, a = listen_.action;
    if (input == SDL_GAMEPAD_BUTTON_GUIDE) {
        note(QStringLiteral("The Guide button pauses the game"));
        return;
    }
    if (!controls::Bindable(input)) {
        note(QStringLiteral("The D-pad moves, as the left stick does"));
        return;
    }
    const QString mine = controls::InputLabel(input, labelPad(p));
    const int from = controls::BindPad(controls_[p], a, input);
    saveControls(p);
    endListening(controls::ActionName(a) + QStringLiteral(": ") + mine +
                 (from >= 0 ? QStringLiteral(" (swapped with ") + controls::ActionName(from) + ')' : QString()));
}

void InputHub::heardKey(int key)
{
    if (key == Qt::Key_Escape) {
        endListening(QString());
        return;
    }
    const int p = listen_.player, a = listen_.action;
    if (p != 0) {
        note(QStringLiteral("The keyboard is player 1's; press a button on the controller"));
        return;
    }
    if (key == Qt::Key_Enter)
        key = Qt::Key_Return;  // the keypad's Enter reads as Enter in the games
    if (controls::KeyDirection(key)) {
        note(QStringLiteral("The arrows and WASD always move"));
        return;
    }
    if (!controls::BindableKey(key)) {
        note(QStringLiteral("That key can't be used"));
        return;
    }
    const int from = controls::BindKey(controls_[p], a, key);
    saveControls(p);
    endListening(controls::ActionName(a) + QStringLiteral(": ") + controls::KeyLabel(key) +
                 (from >= 0 ? QStringLiteral(" (swapped with ") + controls::ActionName(from) + ')' : QString()));
}
