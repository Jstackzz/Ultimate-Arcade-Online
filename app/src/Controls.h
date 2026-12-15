#pragma once
// What the players' buttons do in the games (Settings, CONTROLS). Each action, HIGH PUNCH to START, has the controller
// inputs and, for player 1, the keys that press it: several each (BLOCK is both triggers, RUN both bumpers). A
// controller input is one of SDL's gamepad buttons, so every controller SDL knows has the same ones under the same
// names, or a trigger, which InputHub reads as a button. The rest stays as it is: the directions (the d-pad and left
// stick, the arrows and WASD) and pause (BACK, Guide, Esc), and the menus' own buttons.
//
// settings.ini keeps a player's under [controls] once they differ from the defaults, an action per line; an empty
// line is an action with nothing on it, and a line with nothing usable on it is the default again:
//   p1_block=lefttrigger righttrigger
//   p1_block_keys=I Space
#include <QList>
#include <QString>

#include <cstdint>

class QSettings;
struct SDL_Gamepad;

namespace controls {

enum Action { HighPunch, LowPunch, HighKick, LowKick, Block, Run, Start, kActions };

// controller inputs: SDL's gamepad buttons by number (SDL_GamepadButton), then the two triggers
constexpr int kLeftTrigger = 26;  // SDL_GAMEPAD_BUTTON_COUNT (Controls.cpp checks)
constexpr int kRightTrigger = 27;
constexpr int kInputs = 28;

// one player's
struct Player {
    uint32_t pad[kActions] = {};  // per action, a bit per controller input
    QList<int> keys[kActions];    // per action, Qt keys (player 1's: the keyboard is theirs)
    bool operator==(const Player&) const = default;
};

uint16_t ActionBit(int action);  // its bit in the games (pad::)
QString ActionName(int action);  // "HIGH PUNCH"

// as the app always had them: the arcade panel's two rows on the face buttons (X Y / A B on an Xbox controller), the
// triggers block, the bumpers run, START; U I O / J K L on the keyboard, Space blocks too, Enter starts
Player Defaults(int player);
Player Load(const QSettings& s, int player);
void Save(QSettings& s, int player, const Player& p);

// what can be given to an action: not the directions, nor pause (and Esc cancels while the CONTROLS tab listens)
bool Bindable(int input);
bool BindableKey(int key);
// the arrows and WASD: the games' directions (pad::), always
uint16_t KeyDirection(int key);

// gives action this input or key alone, in place of what it had; the action that had the input or key takes what
// action had (a swap), so nothing is left without one it had before. That action is returned, else -1
int BindPad(Player& p, int action, int input);
int BindKey(Player& p, int action, int key);

// names in settings.ini ("west", "lefttrigger"; "U", "Space"), and back (-1 and 0 when unknown)
QString InputName(int input);
int InputFromName(const QString& name);
QString KeyName(int key);
int KeyFromName(const QString& name);
// names on screen: as that controller labels the input ("X" or "□", "LB" or "L1"; Xbox's for none), a key as its cap
// reads ("U", "SPACE")
QString InputLabel(int input, SDL_Gamepad* pad);
QString KeyLabel(int key);

}  // namespace controls
