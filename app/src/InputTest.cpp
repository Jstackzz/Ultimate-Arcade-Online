// --input-test: InputHub under a script, with no window and no person. Two of SDL's virtual controllers stand in for the
// players' (the PC's own controllers are left out), and every button, trigger, stick and key is pressed in turn; what
// InputHub makes of each is printed: the games' bits for both players, and in the menus the action.
#include "InputTest.h"

#include "Controls.h"
#include "EmuCore.h"
#include "InputHub.h"
#include "Settings.h"

#include <QEventLoop>
#include <QFile>
#include <QMap>
#include <QGuiApplication>
#include <QMetaEnum>
#include <QTimer>

#include <SDL3/SDL.h>

#include <cstdio>

namespace {

void Out(const QString& line)
{
    fprintf(stdout, "%s\n", line.toUtf8().constData());
    fflush(stdout);
}

// lets the hub's poll (every 2 ms) see what changed
void Wait(int ms = 12)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

uint16_t FoldRun(uint16_t raw, bool hasRun)  // as GameSession.cpp's
{
    if (!hasRun && (raw & pad::Run))
        raw = uint16_t((raw & ~pad::Run) | pad::Block);
    return raw;
}

QString Bits(uint16_t b)
{
    static const char* const names[pad::kButtons] = {"UP", "DOWN", "LEFT", "RIGHT", "HP", "BLOCK",
                                                     "HK", "LP", "LK", "RUN", "START", "COIN"};
    QStringList l;
    for (int i = 0; i < pad::kButtons; i++)
        if (b & (1 << i))
            l << names[i];
    return l.isEmpty() ? QStringLiteral("-") : l.join('+');
}

const char* const kButtonNames[SDL_GAMEPAD_BUTTON_COUNT] = {
    "south", "east", "west", "north", "back", "guide", "start", "leftstick", "rightstick", "leftshoulder",
    "rightshoulder", "dpup", "dpdown", "dpleft", "dpright", "misc1", "rightpaddle1", "leftpaddle1", "rightpaddle2",
    "leftpaddle2", "touchpad", "misc2", "misc3", "misc4", "misc5", "misc6"};

QString KeyName(int key)
{
    const char* n = QMetaEnum::fromType<Qt::Key>().valueToKey(key);
    return n ? QString::fromLatin1(n).mid(4) : QString::number(key);  // "Key_Space": "Space"
}

// the keys the table presses: every letter and digit, and the ones a game or the menus could use
QList<int> TableKeys()
{
    QList<int> keys;
    for (int k = Qt::Key_A; k <= Qt::Key_Z; k++)
        keys << k;
    for (int k = Qt::Key_0; k <= Qt::Key_9; k++)
        keys << k;
    keys << Qt::Key_Space << Qt::Key_Return << Qt::Key_Enter << Qt::Key_Escape << Qt::Key_Tab << Qt::Key_Backspace
         << Qt::Key_Up << Qt::Key_Down << Qt::Key_Left << Qt::Key_Right << Qt::Key_Shift << Qt::Key_Control
         << Qt::Key_Alt << Qt::Key_Comma << Qt::Key_Period << Qt::Key_Semicolon << Qt::Key_Slash << Qt::Key_PageUp
         << Qt::Key_PageDown << Qt::Key_Delete << Qt::Key_F1;
    return keys;
}

// The two virtual controllers, one per player, each with every button and axis of SDL's gamepads (virtual button i
// is SDL's gamepad button i), and what the hub said in the menus (nav) or a game (pause)
class Rig {
public:
    explicit Rig(InputHub& hub) : hub_(hub)
    {
        QObject::connect(&hub, &InputHub::nav, &hub, [this](const QString& a) { heard_ << a; });
        QObject::connect(&hub, &InputHub::pauseRequested, &hub, [this] { heard_ << QStringLiteral("pause"); });
    }
    ~Rig()
    {
        for (int i = 0; i < 2; i++) {
            if (pad_[i])
                SDL_CloseGamepad(pad_[i]);
            if (joy_[i])
                SDL_CloseJoystick(joy_[i]);
            if (id_[i])
                SDL_DetachVirtualJoystick(id_[i]);
        }
    }

    // vendor and product: the kind of controller SDL takes it for (its type, so its buttons' names)
    bool attach(Uint16 vendor, Uint16 product)
    {
        for (int i = 0; i < 2; i++) {
            SDL_VirtualJoystickDesc d;
            SDL_INIT_INTERFACE(&d);
            d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
            d.vendor_id = vendor;
            d.product_id = product;
            d.naxes = SDL_GAMEPAD_AXIS_COUNT;
            d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
            d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
            d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
            d.name = i == 0 ? "Input test pad 1" : "Input test pad 2";
            id_[i] = SDL_AttachVirtualJoystick(&d);
            joy_[i] = id_[i] ? SDL_OpenJoystick(id_[i]) : nullptr;
            pad_[i] = id_[i] ? SDL_OpenGamepad(id_[i]) : nullptr;
            if (!joy_[i] || !pad_[i]) {
                Out(QStringLiteral("no virtual controller: ") + QString::fromUtf8(SDL_GetError()));
                return false;
            }
            // the hub opens it from its "added" event, in order: the first is player 1's
            for (int t = 0; t < 100 && hub_.padCount() <= i; t++)
                Wait(5);
            if (hub_.padCount() != i + 1) {
                Out(QStringLiteral("the hub has %1 controllers, not %2").arg(hub_.padCount()).arg(i + 1));
                return false;
            }
        }
        Wait(50);
        heard_.clear();
        return true;
    }

    void button(int player, int b, bool down)
    {
        SDL_SetJoystickVirtualButton(joy_[player], b, down);
        Wait();
    }
    void axis(int player, SDL_GamepadAxis a, int value)
    {
        SDL_SetJoystickVirtualAxis(joy_[player], a, Sint16(qBound(-32768, value, 32767)));
        Wait();
    }
    // an input by its settings.ini name: a button, or a trigger all the way down
    void press(int player, const QString& name, bool down)
    {
        if (name == QLatin1String("lefttrigger") || name == QLatin1String("righttrigger")) {
            trigger(player, name[0] == 'l' ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, down ? 32767 : 0);
            return;
        }
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++)
            if (name == QLatin1String(kButtonNames[b]))
                button(player, b, down);
    }
    // a trigger's travel, 0 to 32767 (the joystick axis it comes from runs from -32768), as SDL then reports it
    int trigger(int player, SDL_GamepadAxis a, int travel)
    {
        axis(player, a, travel * 2 - 32768 + (travel > 0 ? 1 : 0));
        return SDL_GetGamepadAxis(pad_[player], a);
    }

    // the games' bits of both players now
    QString game() const
    {
        return QStringLiteral("p1 %1, p2 %2").arg(Bits(hub_.padState(0)), Bits(hub_.padState(1)));
    }
    // what the hub said since the last time (menu actions, pause)
    QString heard()
    {
        const QString s = heard_.isEmpty() ? QStringLiteral("-") : heard_.join('+');
        heard_.clear();
        return s;
    }

private:
    InputHub& hub_;
    SDL_JoystickID id_[2] = {0, 0};
    SDL_Joystick* joy_[2] = {nullptr, nullptr};
    SDL_Gamepad* pad_[2] = {nullptr, nullptr};
    QStringList heard_;
};

// Every input alone, in a game and in the menus. Its output is the same for every build whose controls are the same,
// so two builds' tables can be compared line by line
void Table(Rig& rig, InputHub& hub)
{
    hub.setGameMode(true);
    Out(QStringLiteral("== games: each controller input alone"));
    for (int p = 0; p < 2; p++) {
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++) {
            rig.button(p, b, true);
            const QString got = rig.game(), heard = rig.heard();
            rig.button(p, b, false);
            Out(QStringLiteral("pad%1 %2: %3 | %4 | after: %5")
                    .arg(p + 1).arg(kButtonNames[b], got, heard, rig.game()));
        }
        for (const auto& [a, name] : {std::pair{SDL_GAMEPAD_AXIS_LEFT_TRIGGER, "lefttrigger"},
                                      std::pair{SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, "righttrigger"}}) {
            rig.trigger(p, a, 32767);
            const QString got = rig.game();
            rig.trigger(p, a, 0);
            Out(QStringLiteral("pad%1 %2: %3 | after: %4").arg(p + 1).arg(name, got, rig.game()));
        }
        // the left stick, either side of its dead zone (16000)
        for (const auto& [a, v, name] :
             {std::tuple{SDL_GAMEPAD_AXIS_LEFTX, -16001, "stick left"}, std::tuple{SDL_GAMEPAD_AXIS_LEFTX, 16001, "stick right"},
              std::tuple{SDL_GAMEPAD_AXIS_LEFTY, -16001, "stick up"}, std::tuple{SDL_GAMEPAD_AXIS_LEFTY, 16001, "stick down"},
              std::tuple{SDL_GAMEPAD_AXIS_LEFTX, -15999, "stick left, in the dead zone"},
              std::tuple{SDL_GAMEPAD_AXIS_RIGHTX, 32767, "right stick right"}}) {
            rig.axis(p, a, v);
            const QString got = rig.game();
            rig.axis(p, a, 0);
            Out(QStringLiteral("pad%1 %2: %3").arg(p + 1).arg(name, got));
        }
    }

    // a trigger blocks past a third of its travel and lets go below a fifth; two triggers held together count as one
    Out(QStringLiteral("== games: the triggers' travel (pad1, then pad2)"));
    const int steps[][2] = {{10900, 0}, {11100, 0}, {6600, 0}, {6400, 0}, {0, 10900}, {0, 11100}, {0, 6600},
                            {0, 6400}, {8000, 0}, {8000, 11100}, {8000, 0}, {6400, 0}, {0, 0}};
    for (int p = 0; p < 2; p++) {
        for (const auto& s : steps) {
            const int lt = rig.trigger(p, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, s[0]);
            const int rt = rig.trigger(p, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, s[1]);
            Out(QStringLiteral("pad%1 lt %2 rt %3: %4").arg(p + 1).arg(lt).arg(rt).arg(rig.game()));
        }
    }

    // a held trigger blocks for as long as it is held, not for a moment
    Out(QStringLiteral("== games: a trigger held for 2 s (BLOCK on how many of 40 looks, 50 ms apart)"));
    for (int p = 0; p < 2; p++) {
        for (const auto& [a, name] : {std::pair{SDL_GAMEPAD_AXIS_LEFT_TRIGGER, "lefttrigger"},
                                      std::pair{SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, "righttrigger"}}) {
            rig.trigger(p, a, 20000);
            int n = 0;
            for (int i = 0; i < 40; i++) {
                Wait(50);
                if (hub.padState(p) & pad::Block)
                    n++;
            }
            rig.trigger(p, a, 0);
            Out(QStringLiteral("pad%1 %2: %3 of 40, after: %4").arg(p + 1).arg(name).arg(n).arg(rig.game()));
        }
    }

    // MK1 and MK2 have no RUN: GameSession's FoldRun (a copy here: it is private to that file) turns it into BLOCK
    Out(QStringLiteral("== games: the pad's bits as MK2 (no RUN) and as MK3 get them"));
    for (int b : {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}) {
        rig.button(0, b, true);
        const uint16_t raw = hub.padState(0);
        rig.button(0, b, false);
        Out(QStringLiteral("pad1 %1: mk2 %2, mk3 %3").arg(kButtonNames[b], Bits(FoldRun(raw, false)), Bits(FoldRun(raw, true))));
    }

    Out(QStringLiteral("== games: keys"));
    for (int key : TableKeys()) {
        const bool taken = hub.keyEvent(key, true, false);
        const QString got = rig.game(), heard = rig.heard();
        hub.keyEvent(key, false, false);
        Out(QStringLiteral("key %1: %2 | %3%4").arg(KeyName(key), got, heard, taken ? QString() : QStringLiteral(" | not taken")));
    }
    // two keys for one action: letting go of one keeps it while the other is down
    hub.keyEvent(Qt::Key_I, true, false);
    hub.keyEvent(Qt::Key_Space, true, false);
    hub.keyEvent(Qt::Key_Space, false, false);
    Out(QStringLiteral("keys I and Space down, then Space up: %1").arg(rig.game()));
    hub.keyEvent(Qt::Key_I, false, false);

    hub.setGameMode(false);
    Out(QStringLiteral("== menus: each controller input alone"));
    for (int p = 0; p < 2; p++) {
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++) {
            rig.button(p, b, true);
            rig.button(p, b, false);
            Out(QStringLiteral("pad%1 %2: %3").arg(p + 1).arg(kButtonNames[b], rig.heard()));
        }
        for (const auto& [a, v, name] :
             {std::tuple{SDL_GAMEPAD_AXIS_LEFTX, -20001, "stick left"}, std::tuple{SDL_GAMEPAD_AXIS_LEFTX, 20001, "stick right"},
              std::tuple{SDL_GAMEPAD_AXIS_LEFTY, -20001, "stick up"}, std::tuple{SDL_GAMEPAD_AXIS_LEFTY, 20001, "stick down"}}) {
            rig.axis(p, a, v);
            rig.axis(p, a, 0);
            Out(QStringLiteral("pad%1 %2: %3").arg(p + 1).arg(name, rig.heard()));
        }
    }
    Out(QStringLiteral("== menus: keys"));
    for (int key : TableKeys()) {
        const bool taken = hub.keyEvent(key, true, false);
        hub.keyEvent(key, false, false);
        Out(QStringLiteral("key %1: %2%3").arg(KeyName(key), rig.heard(), taken ? QString() : QStringLiteral(" | not taken")));
    }
}

// The steps after --input-test, run in order (no steps: "table"). Names: players 1 and 2; inputs as settings.ini
// has them (south, east, west, north, leftshoulder, start, lefttrigger...); actions as it has them (high_punch,
// low_punch, high_kick, low_kick, block, run, start); keys as Qt names them (U, Space, Return).
//   table                      every input alone (the old table: it is the same for the default controls)
//   game | menu                the hub's game mode on or off
//   show                       each player's controls as the page shows them, and each one's bits now
//   ini                        the [controls] section of settings.ini
//   listen:<player>:<action>   Settings, CONTROLS: the next press goes to that action
//   tap:<player>:<input>       a press and let go, as a button or (a trigger) all the way down
//   hold:<player>:<input>:<ms> held for that long
//   play:<player>:<input>      in a game: held, the bits then, let go, the bits after
//   key:<name>                 a key pressed and let go
//   reset:<player>             that player's controls as they first were
//   wait:<ms>
void RunSteps(Rig& rig, InputHub& hub, const QStringList& steps, const QString& iniFile)
{
    QObject::connect(&hub, &InputHub::listened, &hub, [](const QString& r) {
        Out(QStringLiteral("  listened: ") + (r.isEmpty() ? QStringLiteral("cancelled") : r));
    });
    QObject::connect(&hub, &InputHub::listeningChanged, &hub, [&hub] {
        Out(QStringLiteral("  listening: %1%2")
                .arg(hub.listening() ? "yes" : "no", hub.listenNote().isEmpty() ? QString() : " (" + hub.listenNote() + ")"));
    });
    auto action = [](const QString& key) {
        const QString name = key.toUpper().replace('_', ' ');
        for (int a = 0; a < controls::kActions; a++)
            if (controls::ActionName(a) == name)
                return a;
        return -1;
    };
    for (const QString& step : steps) {
        const QStringList w = step.split(':');
        const QString& cmd = w.value(0);
        const int p = w.value(1).toInt() - 1;
        Out(QStringLiteral("> ") + step);
        if (cmd == QLatin1String("table")) {
            Table(rig, hub);
        } else if (cmd == QLatin1String("game") || cmd == QLatin1String("menu")) {
            hub.setGameMode(cmd == QLatin1String("game"));
            Wait(30);
        } else if (cmd == QLatin1String("show")) {
            const QVariantList players = hub.bindings();
            for (int q = 0; q < 2; q++)
                for (const QVariant& a : players[q].toList()) {
                    const QVariantMap m = a.toMap();
                    Out(QStringLiteral("  p%1 %2: pad [%3] keys [%4]")
                            .arg(q + 1).arg(m["name"].toString(), m["pad"].toStringList().join(' '),
                                            m["keys"].toStringList().join(' ')));
                }
            Out(QStringLiteral("  bits now: ") + rig.game());
        } else if (cmd == QLatin1String("ini")) {
            QFile f(iniFile);
            bool in = false;
            if (f.open(QIODevice::ReadOnly | QIODevice::Text))
                while (!f.atEnd()) {
                    const QString line = QString::fromUtf8(f.readLine()).trimmed();
                    if (line.startsWith('['))
                        in = line == QLatin1String("[controls]");
                    else if (in && !line.isEmpty())
                        Out(QStringLiteral("  ") + line);
                }
            Out(in || f.size() ? QStringLiteral("  (end)") : QStringLiteral("  (no file)"));
        } else if (cmd == QLatin1String("listen")) {
            Out(QStringLiteral("  listen: %1").arg(hub.listen(p, action(w.value(2))) ? "yes" : "refused"));
        } else if (cmd == QLatin1String("tap") || cmd == QLatin1String("hold") || cmd == QLatin1String("play")) {
            const bool toGame = cmd == QLatin1String("play");
            rig.press(p, w.value(2), true);
            if (cmd == QLatin1String("hold")) {  // the game's bits for the whole hold, a look every 50 ms
                QMap<QString, int> seen;
                const int looks = w.value(3).toInt() / 50;
                for (int i = 0; i < looks; i++) {
                    Wait(50);
                    seen[Bits(hub.padState(p))]++;
                }
                QStringList parts;
                for (auto it = seen.begin(); it != seen.end(); ++it)
                    parts << QStringLiteral("%1 on %2").arg(it.key()).arg(it.value());
                Out(QStringLiteral("  held, %1 looks: %2").arg(looks).arg(parts.join(QStringLiteral(", "))));
            } else {
                Wait(60);
            }
            if (toGame)
                Out(QStringLiteral("  while held: ") + rig.game());
            rig.press(p, w.value(2), false);
            Wait(30);
            if (toGame)
                Out(QStringLiteral("  after: ") + rig.game());
        } else if (cmd == QLatin1String("key")) {
            const int key = controls::KeyFromName(w.value(1));
            hub.keyEvent(key, true, false);
            Wait(60);
            if (hub.gameMode())
                Out(QStringLiteral("  while held: ") + rig.game());
            hub.keyEvent(key, false, false);
            Wait(30);
        } else if (cmd == QLatin1String("reset")) {
            hub.resetBindings(p);
        } else if (cmd == QLatin1String("wait")) {
            Wait(w.value(1).toInt());
        } else {
            Out(QStringLiteral("  unknown step"));
        }
        const QString heard = rig.heard();
        if (heard != QLatin1String("-"))
            Out(QStringLiteral("  menus heard: ") + heard);
    }
}

}  // namespace

int InputTest(QGuiApplication& app, const QStringList& args)
{
    Q_UNUSED(app);
    // only the virtual controllers: none of the PC's own (their drivers off before the hub starts SDL's)
    for (const char* hint : {SDL_HINT_JOYSTICK_RAWINPUT, SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_DIRECTINPUT,
                             SDL_HINT_JOYSTICK_WGI, SDL_HINT_JOYSTICK_GAMEINPUT, SDL_HINT_JOYSTICK_HIDAPI})
        SDL_SetHint(hint, "0");
    Settings settings;
    InputHub hub;
    int rc = 0;
    {
        Rig rig(hub);
        // vid=054c:09cc makes them another kind of controller (a PlayStation 4's, here), for the labels
        QStringList steps = args.mid(args.indexOf(QStringLiteral("--input-test")) + 1);
        Uint16 vendor = 0x045e, product = 0x028e;  // an Xbox 360 controller
        for (const QString& s : steps)
            if (s.startsWith(QLatin1String("vid="))) {
                vendor = s.mid(4).section(':', 0, 0).toUShort(nullptr, 16);
                product = s.mid(4).section(':', 1).toUShort(nullptr, 16);
            }
        steps.removeIf([](const QString& s) { return s.startsWith(QLatin1String("vid=")); });
        if (!rig.attach(vendor, product))
            return 2;
        if (steps.isEmpty())
            steps << QStringLiteral("table");
        RunSteps(rig, hub, steps, settings.dataDir() + QStringLiteral("/settings.ini"));
    }
    return rc;
}
