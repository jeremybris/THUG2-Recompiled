// The game's cheats as switches, each off until turned on in the Cheats page (src/game/recomp_menu.cpp builds the
// page's script; src/game/hooks.cpp makes the game see the flags of the cheats that are on).
//
// The game keeps its unlocks and cheats as numbered flags in the career, which a save game holds. A code typed in
// the game's Cheat Codes screen ran a script that set some of them for good. Here nothing is set: while a cheat is
// on, the game is told that its flags are set, and the career and the save games stay as the player earned them.
#pragma once
#include <cstdint>
#include <vector>

namespace cheats {

struct Flag {
    const char* name;  // the script global that holds the flag's number: the game's code asks by this name
    uint32_t index;    // the flag's number: the game's scripts ask by it
    bool keep_clear;   // the game sets this flag itself while it reads as set: kept out of the career
};
struct Cheat {
    const char* key;  // in the settings file: cheat_<key>
    const char* english;
    const char* french;
    const char* german;
    std::vector<Flag> flags;
    bool on;
};

std::vector<Cheat>& All();
void Toggle(int cheat);  // saved
void AllOff();           // not saved: the caller saves

// a flag of a cheat that is on
bool Forced(uint32_t index);
bool ForcedByName(uint32_t name_checksum);
bool KeptClear(uint32_t index);

}  // namespace cheats
