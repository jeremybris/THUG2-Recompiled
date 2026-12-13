// The port's settings as rows of the game's own "Recomp Settings" menu (src/game/recomp_menu.cpp builds the menu
// script; these are the values behind it).
#pragma once
#include <string>

namespace recomp {

inline constexpr int kAspectRow = 3;
int Rows();
const char* Label(int row);
std::string Value(int row);  // what the row shows
bool Slider(int row);        // the row is a range: left and right move it
// dir 0: to the row's next value, wrapping; -1 and 1: a slider one step down or up, stopping at its ends.
// Applied and saved.
void Step(int row, int dir = 0);
// Every row back to its value on a first run. Applied and saved.
void Reset();

}  // namespace recomp
