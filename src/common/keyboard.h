#pragma once

namespace input {
struct Pad;
}

// GameInfo::pad: the keyboard as the controller on port 0
void KeyboardPad(int port, input::Pad& pad);
