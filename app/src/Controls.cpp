#include "Controls.h"

#include "EmuCore.h"

#include <QKeySequence>
#include <QMetaEnum>
#include <QRegularExpression>
#include <QSettings>

#include <SDL3/SDL.h>

namespace controls {

static_assert(kLeftTrigger == SDL_GAMEPAD_BUTTON_COUNT, "the triggers come after SDL's buttons");
static_assert(kInputs <= 32, "a bit per controller input");

namespace {

constexpr uint32_t Bit(int input) { return 1u << input; }

struct ActionInfo {
    const char* name;  // on screen
    const char* key;   // in settings.ini
    uint16_t bit;
};
const ActionInfo kAction[kActions] = {
    {"HIGH PUNCH", "high_punch", pad::HighPunch}, {"LOW PUNCH", "low_punch", pad::LowPunch},
    {"HIGH KICK", "high_kick", pad::HighKick},    {"LOW KICK", "low_kick", pad::LowKick},
    {"BLOCK", "block", pad::Block},               {"RUN", "run", pad::Run},
    {"START", "start", pad::Start},
};

// settings.ini's names: SDL's gamepad buttons in their order, the face buttons by where they sit (an Xbox
// controller's A and a PlayStation one's cross are both south), then the triggers
const char* const kInputNames[kInputs] = {
    "south", "east", "west", "north", "back", "guide", "start", "leftstick", "rightstick", "leftshoulder",
    "rightshoulder", "dpup", "dpdown", "dpleft", "dpright", "misc1", "rightpaddle1", "leftpaddle1", "rightpaddle2",
    "leftpaddle2", "touchpad", "misc2", "misc3", "misc4", "misc5", "misc6", "lefttrigger", "righttrigger"};

QString SettingKey(int player, int action, bool keys)
{
    return QStringLiteral("controls/p%1_%2%3")
        .arg(player + 1)
        .arg(QLatin1String(kAction[action].key), keys ? QStringLiteral("_keys") : QString());
}

// a line's words, apart by spaces or commas (QSettings reads "a, b" as a list)
QStringList Words(const QVariant& v)
{
    static const QRegularExpression gap(QStringLiteral("[\\s,]+"));
    return v.toStringList().join(' ').split(gap, Qt::SkipEmptyParts);
}

}  // namespace

uint16_t ActionBit(int action) { return action >= 0 && action < kActions ? kAction[action].bit : 0; }

QString ActionName(int action)
{
    return action >= 0 && action < kActions ? QString::fromLatin1(kAction[action].name) : QString();
}

Player Defaults(int player)
{
    Player p;
    p.pad[HighPunch] = Bit(SDL_GAMEPAD_BUTTON_WEST);
    p.pad[LowPunch] = Bit(SDL_GAMEPAD_BUTTON_SOUTH);
    p.pad[HighKick] = Bit(SDL_GAMEPAD_BUTTON_NORTH);
    p.pad[LowKick] = Bit(SDL_GAMEPAD_BUTTON_EAST);
    p.pad[Block] = Bit(kLeftTrigger) | Bit(kRightTrigger);
    p.pad[Run] = Bit(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) | Bit(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    p.pad[Start] = Bit(SDL_GAMEPAD_BUTTON_START);
    if (player == 0) {
        p.keys[HighPunch] = {Qt::Key_U};
        p.keys[LowPunch] = {Qt::Key_J};
        p.keys[HighKick] = {Qt::Key_O};
        p.keys[LowKick] = {Qt::Key_L};
        p.keys[Block] = {Qt::Key_I, Qt::Key_Space};
        p.keys[Run] = {Qt::Key_K};
        p.keys[Start] = {Qt::Key_Return};
    }
    return p;
}

Player Load(const QSettings& s, int player)
{
    Player p = Defaults(player);
    for (int a = 0; a < kActions; a++) {
        const QString padKey = SettingKey(player, a, false);
        if (s.contains(padKey)) {
            uint32_t inputs = 0;
            bool unusable = false;
            for (const QString& w : Words(s.value(padKey))) {
                const int in = InputFromName(w);
                if (Bindable(in))
                    inputs |= Bit(in);
                else
                    unusable = true;
            }
            if (inputs || !unusable)
                p.pad[a] = inputs;
        }
        const QString keysKey = SettingKey(player, a, true);
        if (player == 0 && s.contains(keysKey)) {
            QList<int> keys;
            bool unusable = false;
            for (const QString& w : Words(s.value(keysKey))) {
                const int k = KeyFromName(w);
                if (!BindableKey(k))
                    unusable = true;
                else if (!keys.contains(k))
                    keys << k;
            }
            if (!keys.isEmpty() || !unusable)
                p.keys[a] = keys;
        }
    }
    return p;
}

void Save(QSettings& s, int player, const Player& p)
{
    // all of a player's actions once one differs, so the file shows the whole layout; none when it is the default
    const bool asDefault = p == Defaults(player);
    for (int a = 0; a < kActions; a++) {
        const QString padKey = SettingKey(player, a, false), keysKey = SettingKey(player, a, true);
        if (asDefault) {
            s.remove(padKey);
            s.remove(keysKey);
            continue;
        }
        QStringList inputs, keys;
        for (int in = 0; in < kInputs; in++)
            if (p.pad[a] & Bit(in))
                inputs << InputName(in);
        s.setValue(padKey, inputs.join(' '));
        if (player == 0) {
            for (int k : p.keys[a])
                keys << KeyName(k);
            s.setValue(keysKey, keys.join(' '));
        }
    }
}

bool Bindable(int input)
{
    switch (input) {
    case SDL_GAMEPAD_BUTTON_BACK:
    case SDL_GAMEPAD_BUTTON_GUIDE:
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        return false;
    default:
        return input >= 0 && input < kInputs;
    }
}

uint16_t KeyDirection(int key)
{
    switch (key) {
    case Qt::Key_Up: case Qt::Key_W: return pad::Up;
    case Qt::Key_Down: case Qt::Key_S: return pad::Down;
    case Qt::Key_Left: case Qt::Key_A: return pad::Left;
    case Qt::Key_Right: case Qt::Key_D: return pad::Right;
    default: return 0;
    }
}

bool BindableKey(int key)
{
    // Esc pauses, F11 switches full screen, and the keypad's Enter comes in as Enter (InputHub)
    return key > 0 && key != Qt::Key_unknown && key != Qt::Key_Escape && key != Qt::Key_F11 &&
           key != Qt::Key_Enter && !KeyDirection(key);
}

int BindPad(Player& p, int action, int input)
{
    const uint32_t had = p.pad[action];
    if (had == Bit(input))
        return -1;
    int from = -1;
    for (int a = 0; a < kActions; a++) {
        if (a != action && (p.pad[a] & Bit(input))) {
            p.pad[a] = (p.pad[a] & ~Bit(input)) | had;  // a swap
            from = a;
        }
    }
    p.pad[action] = Bit(input);
    return from;
}

int BindKey(Player& p, int action, int key)
{
    const QList<int> had = p.keys[action];
    if (had == QList<int>{key})
        return -1;
    int from = -1;
    for (int a = 0; a < kActions; a++) {
        if (a != action && p.keys[a].removeAll(key) > 0) {
            for (int k : had)
                if (!p.keys[a].contains(k))
                    p.keys[a] << k;
            from = a;
        }
    }
    p.keys[action] = {key};
    return from;
}

QString InputName(int input)
{
    return input >= 0 && input < kInputs ? QString::fromLatin1(kInputNames[input]) : QString();
}

int InputFromName(const QString& name)
{
    for (int i = 0; i < kInputs; i++)
        if (name.compare(QLatin1String(kInputNames[i]), Qt::CaseInsensitive) == 0)
            return i;
    // SDL's own mapping names as well ("a" is south, "paddle1" the right one)
    const SDL_GamepadButton b = SDL_GetGamepadButtonFromString(name.toLatin1().constData());
    return b == SDL_GAMEPAD_BUTTON_INVALID ? -1 : int(b);
}

QString KeyName(int key)
{
    const char* n = QMetaEnum::fromType<Qt::Key>().valueToKey(key);
    return n && qstrncmp(n, "Key_", 4) == 0 ? QString::fromLatin1(n + 4) : QString::number(key);
}

int KeyFromName(const QString& name)
{
    if (name.compare(QLatin1String("Enter"), Qt::CaseInsensitive) == 0)
        return Qt::Key_Return;  // as the key is labelled
    const QMetaEnum keys = QMetaEnum::fromType<Qt::Key>();
    for (int i = 0; i < keys.keyCount(); i++)
        if (qstrncmp(keys.key(i), "Key_", 4) == 0 && name.compare(QLatin1String(keys.key(i) + 4), Qt::CaseInsensitive) == 0)
            return keys.value(i);
    // a key with no name of its own is kept by number
    bool number = false;
    const int k = name.toInt(&number);
    return number && k > 0 ? k : 0;
}

QString InputLabel(int input, SDL_Gamepad* pad)
{
    if (input < 0 || input >= kInputs)
        return QString();
    const SDL_GamepadType type = pad ? SDL_GetGamepadType(pad) : SDL_GAMEPAD_TYPE_XBOXONE;
    const bool sony = type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5;
    const bool nintendo =
        type >= SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO && type <= SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR;
    const bool cube = type == SDL_GAMEPAD_TYPE_GAMECUBE;
    // the face buttons: as that kind of controller labels them (a Switch's A is east); Xbox's for any other
    if (input <= SDL_GAMEPAD_BUTTON_NORTH) {
        switch (SDL_GetGamepadButtonLabelForType(type, SDL_GamepadButton(input))) {
        case SDL_GAMEPAD_BUTTON_LABEL_A: return QStringLiteral("A");
        case SDL_GAMEPAD_BUTTON_LABEL_B: return QStringLiteral("B");
        case SDL_GAMEPAD_BUTTON_LABEL_X: return QStringLiteral("X");
        case SDL_GAMEPAD_BUTTON_LABEL_Y: return QStringLiteral("Y");
        case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return QStringLiteral("\u2715");
        case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return QStringLiteral("\u25CB");
        case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return QStringLiteral("\u25A1");
        case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return QStringLiteral("\u25B3");
        default: break;
        }
    }
    // the rest by kind: PlayStation, Nintendo, GameCube, else Xbox
    const bool x360 = type == SDL_GAMEPAD_TYPE_XBOX360, ps3 = type == SDL_GAMEPAD_TYPE_PS3,
               ps4 = type == SDL_GAMEPAD_TYPE_PS4;
    auto kind = [&](const char* x, const char* p, const char* n, const char* g) {
        return QString::fromUtf8(sony ? p : nintendo ? n : cube ? g : x);
    };
    switch (input) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return QStringLiteral("SOUTH");
    case SDL_GAMEPAD_BUTTON_EAST: return QStringLiteral("EAST");
    case SDL_GAMEPAD_BUTTON_WEST: return QStringLiteral("WEST");
    case SDL_GAMEPAD_BUTTON_NORTH: return QStringLiteral("NORTH");
    case SDL_GAMEPAD_BUTTON_BACK: return kind(x360 ? "BACK" : "VIEW", ps3 ? "SELECT" : ps4 ? "SHARE" : "CREATE", "-", "BACK");
    case SDL_GAMEPAD_BUTTON_GUIDE: return kind("XBOX", "PS", "HOME", "GUIDE");
    case SDL_GAMEPAD_BUTTON_START: return kind(x360 ? "START" : "MENU", ps3 ? "START" : "OPTIONS", "+", "START");
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return kind("LS", "L3", "LS", "L STICK");
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return kind("RS", "R3", "RS", "C STICK");
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return kind("LB", "L1", "L", "L");
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return kind("RB", "R1", "R", "Z");
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return QStringLiteral("D-PAD UP");
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return QStringLiteral("D-PAD DOWN");
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return QStringLiteral("D-PAD LEFT");
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return QStringLiteral("D-PAD RIGHT");
    case SDL_GAMEPAD_BUTTON_MISC1: return kind("SHARE", "MIC", "CAPTURE", "MISC 1");
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1: return kind("P1", "RB", "R SR", "R PADDLE 1");
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1: return kind("P3", "LB", "L SL", "L PADDLE 1");
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2: return kind("P2", "R FN", "R SL", "R PADDLE 2");
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2: return kind("P4", "L FN", "L SR", "L PADDLE 2");
    case SDL_GAMEPAD_BUTTON_TOUCHPAD: return QStringLiteral("TOUCHPAD");
    case kLeftTrigger: return kind("LT", "L2", "ZL", "L TRIGGER");
    case kRightTrigger: return kind("RT", "R2", "ZR", "R TRIGGER");
    default: return QStringLiteral("MISC %1").arg(input - SDL_GAMEPAD_BUTTON_MISC2 + 2);  // MISC2 to MISC6
    }
}

QString KeyLabel(int key)
{
    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter: return QStringLiteral("ENTER");
    case Qt::Key_Space: return QStringLiteral("SPACE");
    case Qt::Key_Shift: return QStringLiteral("SHIFT");
    case Qt::Key_Control: return QStringLiteral("CTRL");
    case Qt::Key_Alt: return QStringLiteral("ALT");
    case Qt::Key_Meta: return QStringLiteral("WIN");
    default: break;
    }
    const QString s = QKeySequence(key).toString(QKeySequence::NativeText);
    return (s.isEmpty() ? KeyName(key) : s).toUpper();
}

}  // namespace controls
