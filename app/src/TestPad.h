#pragma once
// Tests: a virtual controller in this process, in place of the PC's own (their drivers are off), pressed by a step
// ("vpad:a", "vpad:start:300"). The launcher and the game's process each have one when --vpad is given, both pressed at
// once by the --shot harness, as one real controller is seen by both: what each app made of the press shows the
// controller rule (InputHub's controllersOn; MKA_INPUT_LOG=1 prints it).
#include <QString>

struct SDL_Joystick;

class TestPad {
public:
    static void disableRealPads();  // before InputHub starts SDL's gamepads
    bool attach();                  // after
    ~TestPad();
    // a button (a, b, x, y, start, back, up, down, left, right, lb, rb) down for ms (default 120), then up
    void press(const QString& spec);

private:
    SDL_Joystick* joy_ = nullptr;
    unsigned id_ = 0;
};
