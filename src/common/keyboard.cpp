// Keyboard as the first controller, merged over whatever pad is plugged into port 0.
//
//   Arrows        d-pad                 W A S D   left stick        I J K L   right stick
//   Space / Num2  A  (ollie, confirm)   E / Num6  B  (grab, back)
//   Q / Num4      X  (flip)             R / Num8  Y  (grind)
//   1 / Num7      White                 2 / Num9  Black
//   Z / Num1      left trigger          C / Num3  right trigger
//   F             left stick click      G         right stick click
//   Enter         Start                 Backspace Back
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifdef _WIN32
#include <windows.h>
#else
#include <SDL3/SDL_scancode.h>

#include "app/app.h"
#endif

#include "common/keyboard.h"
#include "core/input.h"

namespace {

#ifndef _WIN32
// Linux: the same keys by their Windows codes, read from SDL's keyboard state
enum {
    VK_BACK = 0x08, VK_RETURN = 0x0D, VK_SPACE = 0x20, VK_LEFT = 0x25, VK_UP, VK_RIGHT, VK_DOWN,
    VK_NUMPAD1 = 0x61, VK_NUMPAD2, VK_NUMPAD3, VK_NUMPAD4, VK_NUMPAD5, VK_NUMPAD6, VK_NUMPAD7, VK_NUMPAD8, VK_NUMPAD9,
};

bool Down(int vk) {
    int code = SDL_SCANCODE_UNKNOWN;
    if (vk >= 'A' && vk <= 'Z') code = SDL_SCANCODE_A + (vk - 'A');
    else if (vk >= '1' && vk <= '9') code = SDL_SCANCODE_1 + (vk - '1');
    else if (vk >= VK_NUMPAD1 && vk <= VK_NUMPAD9) code = SDL_SCANCODE_KP_1 + (vk - VK_NUMPAD1);
    else if (vk == VK_BACK) code = SDL_SCANCODE_BACKSPACE;
    else if (vk == VK_RETURN) code = SDL_SCANCODE_RETURN;
    else if (vk == VK_SPACE) code = SDL_SCANCODE_SPACE;
    else if (vk == VK_LEFT) code = SDL_SCANCODE_LEFT;
    else if (vk == VK_UP) code = SDL_SCANCODE_UP;
    else if (vk == VK_RIGHT) code = SDL_SCANCODE_RIGHT;
    else if (vk == VK_DOWN) code = SDL_SCANCODE_DOWN;
    return app::KeyDown(code);
}
bool Either(int a, int b) { return Down(a) || Down(b); }
bool Focused() { return true; }  // app::KeyDown reports no key while another window has the keyboard
#else
bool Down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
bool Either(int a, int b) { return Down(a) || Down(b); }

// keys count only while one of this process's windows has the focus
bool Focused() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (!fg) return false;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}
#endif

}  // namespace

void KeyboardPad(int port, input::Pad& pad) {
    if (port != 0) return;
    pad.connected = true;  // the keyboard is always there
    if (!Focused()) return;

    // dpad up/down/left/right, start, back, left thumb, right thumb
    if (Down(VK_UP)) pad.buttons |= 0x0001;
    if (Down(VK_DOWN)) pad.buttons |= 0x0002;
    if (Down(VK_LEFT)) pad.buttons |= 0x0004;
    if (Down(VK_RIGHT)) pad.buttons |= 0x0008;
    if (Down(VK_RETURN)) pad.buttons |= 0x0010;
    if (Down(VK_BACK)) pad.buttons |= 0x0020;
    if (Down('F')) pad.buttons |= 0x0040;
    if (Down('G')) pad.buttons |= 0x0080;

    // A B X Y black white left trigger right trigger
    if (Either(VK_SPACE, VK_NUMPAD2)) pad.analog[0] = 255;
    if (Either('E', VK_NUMPAD6)) pad.analog[1] = 255;
    if (Either('Q', VK_NUMPAD4)) pad.analog[2] = 255;
    if (Either('R', VK_NUMPAD8)) pad.analog[3] = 255;
    if (Either('2', VK_NUMPAD9)) pad.analog[4] = 255;
    if (Either('1', VK_NUMPAD7)) pad.analog[5] = 255;
    if (Either('Z', VK_NUMPAD1)) pad.analog[6] = 255;
    if (Either('C', VK_NUMPAD3)) pad.analog[7] = 255;

    auto stick = [](int neg, int pos, int16_t& axis) {
        int v = (Down(pos) ? 32767 : 0) - (Down(neg) ? 32767 : 0);
        if (v) axis = int16_t(v);
    };
    stick('A', 'D', pad.lx);
    stick('S', 'W', pad.ly);
    stick('J', 'L', pad.rx);
    stick('K', 'I', pad.ry);
}
