#include "common/cheats.h"

#include <string>

#include "app/app.h"

namespace cheats {

namespace {

// the engine's name checksum: CRC-32 of the lower case name, without the final inversion
uint32_t Crc(const char* s) {
    uint32_t c = 0xFFFFFFFF;
    for (; *s; s++) {
        char ch = *s >= 'A' && *s <= 'Z' ? char(*s + 32) : *s;
        c ^= uint8_t(ch);
        for (int i = 0; i < 8; i++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return c;
}

Cheat Skater(const char* key, const char* label, const char* flag, uint32_t index) {
    return {key, label, label, label, {{flag, index, false}}, false};
}
Cheat Gameplay(const char* key, const char* label, const char* flag, uint32_t index) {
    return {key, label, label, label, {{flag, index, true}}, false};
}
Cheat Pedestrians(int group) {
    static std::string keys[8], labels[8], flags[8];
    int i = group - 1;
    keys[i] = "pedestrians_" + std::to_string(group);
    labels[i] = "Pedestrians " + std::to_string(group);
    flags[i] = "SKATER_UNLOCKED_PEDGROUP" + std::to_string(group);
    return {keys[i].c_str(), labels[i].c_str(), labels[i].c_str(), labels[i].c_str(),
            {{"SKATER_UNLOCKED_PEDS", 113, false}, {flags[i].c_str(), uint32_t(449 + group), false}}, false};
}

// The cheats of the Xbox game's code table (Cheat_Array_Xbox in mainmenu_scripts.qb), each with the flags its
// script set (scripts\game\misc\cheats.qb; the numbers are in global_flags.qb). The five gameplay cheats' codes only
// unlocked a switch in the pause menu's Cheats page; here the switch is the cheat itself.
std::vector<Cheat> Table() {
    std::vector<Cheat> t;
    t.push_back({"all_levels", "All Levels", "Tous les niveaux", "Alle Level",
                 {{"LEVEL_UNLOCKED_TR", 101}, {"LEVEL_UNLOCKED_BO", 102}, {"LEVEL_UNLOCKED_BA", 103},
                  {"LEVEL_UNLOCKED_BE", 104}, {"LEVEL_UNLOCKED_AU", 105}, {"LEVEL_UNLOCKED_NO", 106},
                  {"LEVEL_UNLOCKED_ST", 107}, {"LEVEL_UNLOCKED_SE", 108},
                  {"LEVEL_BRACKET_UNLOCKED_1", 427}, {"LEVEL_BRACKET_UNLOCKED_2", 428}, {"LEVEL_BRACKET_UNLOCKED_3", 429},
                  {"LEVEL_BRACKET_UNLOCKED_4", 430}, {"LEVEL_BRACKET_UNLOCKED_5", 431}, {"LEVEL_BRACKET_UNLOCKED_6", 432},
                  {"LEVEL_BRACKET_UNLOCKED_7", 433}, {"LEVEL_BRACKET_UNLOCKED_8", 434}, {"LEVEL_BRACKET_UNLOCKED_9", 435},
                  {"GAME_CLASSIC_UNLOCKED_SE2", 240},
                  {"LEVEL_SEEN_TR", 214}, {"LEVEL_SEEN_BO", 215}, {"LEVEL_SEEN_BA", 216}, {"LEVEL_SEEN_BE", 217},
                  {"LEVEL_SEEN_AU", 218}, {"LEVEL_SEEN_NO", 219}, {"LEVEL_SEEN_ST", 220}, {"LEVEL_SEEN_SE", 221},
                  {"LEVEL_SEEN_SE2", 222}, {"LEVEL_SEEN_SC", 223}, {"LEVEL_SEEN_PH", 224}, {"LEVEL_SEEN_DJ", 228},
                  {"LEVEL_SEEN_LA", 229}, {"LEVEL_SEEN_CA", 230}, {"LEVEL_SEEN_AP", 231}},
                 false});
    t.push_back({"all_movies", "All Movies", "Tous les films", "Alle Filme",
                 {{"MOVIE_UNLOCKED_WDT", 140}, {"MOVIE_UNLOCKED_PRO_BAILS", 141}, {"MOVIE_UNLOCKED_PRO_BAILS2", 142},
                  {"MOVIE_UNLOCKED_NS_BAILS", 143}},
                 false});
    t.push_back(Gameplay("always_special", "Always Special", "CHEAT_ALWAYS_SPECIAL", 186));
    t.push_back(Gameplay("perfect_rail", "Perfect Rail", "CHEAT_PERFECT_RAIL", 187));
    t.push_back(Gameplay("perfect_skitch", "Perfect Skitch", "CHEAT_PERFECT_SKITCH", 196));
    t.push_back(Gameplay("perfect_manual", "Perfect Manual", "CHEAT_PERFECT_MANUAL", 191));
    t.push_back(Gameplay("moon_gravity", "Moon Gravity", "CHEAT_MOON", 193));
    t.push_back(Skater("natas_kaupas", "Natas Kaupas", "SKATER_UNLOCKED_NATAS", 447));
    t.push_back(Skater("nigel_beaverhausen", "Nigel Beaverhausen", "SKATER_UNLOCKED_NIGEL", 444));
    t.push_back(Skater("paulie", "Paulie Ryan", "SKATER_UNLOCKED_PAULIE", 442));
    t.push_back(Skater("phil_margera", "Phil Margera", "SKATER_UNLOCKED_PHIL", 440));
    t.push_back(Skater("shrek", "Shrek", "SKATER_UNLOCKED_SHREK", 110));
    t.push_back(Skater("soldier", "Soldier", "SKATER_UNLOCKED_SOLDIER", 111));
    t.push_back(Skater("the_hand", "The Hand", "SKATER_UNLOCKED_HAND", 441));
    t.push_back(Skater("steve_o", "Steve-O", "SKATER_UNLOCKED_STEVEO", 445));
    t.push_back(Skater("jesse_james", "Jesse James", "SKATER_UNLOCKED_JESSEJAMES", 446));
    t.push_back(Skater("thps_tony_hawk", "THPS Tony Hawk", "SKATER_UNLOCKED_THPS", 142));
    t.push_back({"story_skaters", "Story Skaters", "Skaters du scenario", "Story-Skater",
                 {{"SKATER_UNLOCKED_BENFRANKLIN", 480}, {"SKATER_UNLOCKED_BULLFIGHTER", 482},
                  {"SKATER_UNLOCKED_GRAFFITITAGGER", 484}, {"SKATER_UNLOCKED_SHRIMPVENDOR", 487},
                  {"SKATER_UNLOCKED_JESTER", 488}, {"SKATER_UNLOCKED_SHECKLER", 490}},
                 false});
    for (int group = 1; group <= 8; group++) t.push_back(Pedestrians(group));
    return t;
}

}  // namespace

std::vector<Cheat>& All() {
    static std::vector<Cheat> all = Table();
    return all;
}

void Toggle(int cheat) {
    std::vector<Cheat>& all = All();
    if (cheat < 0 || cheat >= int(all.size())) return;
    all[cheat].on = !all[cheat].on;
    app::Save();
}

void AllOff() {
    for (Cheat& c : All()) c.on = false;
}

bool Forced(uint32_t index) {
    for (const Cheat& c : All())
        if (c.on)
            for (const Flag& f : c.flags)
                if (f.index == index) return true;
    return false;
}

bool ForcedByName(uint32_t name_checksum) {
    struct Named { uint32_t checksum; const bool* on; };
    static const std::vector<Named> names = [] {
        std::vector<Named> n;
        for (const Cheat& c : All())
            for (const Flag& f : c.flags) n.push_back({Crc(f.name), &c.on});
        return n;
    }();
    for (const Named& n : names)
        if (n.checksum == name_checksum && *n.on) return true;
    return false;
}

bool KeptClear(uint32_t index) {
    for (const Cheat& c : All())
        if (c.on)
            for (const Flag& f : c.flags)
                if (f.index == index && f.keep_clear) return true;
    return false;
}

}  // namespace cheats
