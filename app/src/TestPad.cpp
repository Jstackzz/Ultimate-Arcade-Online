#include "TestPad.h"

#include <QCoreApplication>
#include <QMap>
#include <QStringList>
#include <QTimer>
#include <QWindow>

#include <cstdio>

#include <SDL3/SDL.h>

#include <windows.h>

void TestPad::disableRealPads()
{
    for (const char* hint : {SDL_HINT_JOYSTICK_RAWINPUT, SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_DIRECTINPUT,
                             SDL_HINT_JOYSTICK_WGI, SDL_HINT_JOYSTICK_GAMEINPUT, SDL_HINT_JOYSTICK_HIDAPI})
        SDL_SetHint(hint, "0");
}

bool TestPad::attach()
{
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.vendor_id = 0x045e;  // an Xbox 360 controller
    d.product_id = 0x028e;
    d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    d.name = "Test pad";
    id_ = SDL_AttachVirtualJoystick(&d);
    joy_ = id_ ? SDL_OpenJoystick(id_) : nullptr;
    if (!joy_)
        fprintf(stdout, "test pad: none (%s)\n", SDL_GetError());
    return joy_ != nullptr;
}

TestPad::~TestPad()
{
    if (joy_)
        SDL_CloseJoystick(joy_);
    if (id_)
        SDL_DetachVirtualJoystick(id_);
}

void TestPad::press(const QString& spec)
{
    static const QMap<QString, int> buttons = {
        {"a", SDL_GAMEPAD_BUTTON_SOUTH},          {"b", SDL_GAMEPAD_BUTTON_EAST},
        {"x", SDL_GAMEPAD_BUTTON_WEST},           {"y", SDL_GAMEPAD_BUTTON_NORTH},
        {"start", SDL_GAMEPAD_BUTTON_START},      {"back", SDL_GAMEPAD_BUTTON_BACK},
        {"up", SDL_GAMEPAD_BUTTON_DPAD_UP},       {"down", SDL_GAMEPAD_BUTTON_DPAD_DOWN},
        {"left", SDL_GAMEPAD_BUTTON_DPAD_LEFT},   {"right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
        {"lb", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER}, {"rb", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}};
    const QStringList p = spec.split(':');
    if (!joy_ || !buttons.contains(p.value(0)))
        return;
    const int button = buttons.value(p.value(0));
    const int ms = p.size() > 1 ? p.value(1).toInt() : 120;
    SDL_SetJoystickVirtualButton(joy_, button, true);
    SDL_Joystick* joy = joy_;
    QTimer::singleShot(ms, Qt::PreciseTimer, QCoreApplication::instance(),
                       [joy, button] { SDL_SetJoystickVirtualButton(joy, button, false); });
}

void TestPad::bringToFront(QWindow* window)
{
    if (!window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    const HWND before = GetForegroundWindow();
    const DWORD fgThread = before ? GetWindowThreadProcessId(before, nullptr) : 0;
    const DWORD me = GetCurrentThreadId();
    if (fgThread && fgThread != me)
        AttachThreadInput(me, fgThread, TRUE);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    if (fgThread && fgThread != me)
        AttachThreadInput(me, fgThread, FALSE);
}
