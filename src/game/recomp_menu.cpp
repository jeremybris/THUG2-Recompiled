// "Recomp Settings" in the game's own options menus.
//
// The game's menus are scripts (.qb files of tokens) run by its script engine. As the two options menu files are
// parsed, an item is added to each menu and three new scripts are appended: the settings page, built with the same
// menu scripts the game's Display Options page uses, the script a row runs when chosen, and the page's way back.
// The scripts reach the host through PrintMemInfo, a script function no retail script needs: called with recomp_get
// or recomp_step it returns the row's value in recomp_text.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cctype>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "app/app.h"
#include "common/cheats.h"
#include "common/recomp_menu.h"
#include "core/log.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// script engine, default.xbe
constexpr uint32_t kStructGetInteger = 0x3EBD0;  // thiscall CStruct::GetInteger(name, int*, assert)
constexpr uint32_t kStructAddString = 0x3FF90;   // thiscall CStruct::AddString(name, const char*)
constexpr uint32_t kScriptParams = 0x14;         // CScript: the script's own parameters, a CStruct*

// the engine's name checksum: CRC-32 of the lower case name, without the final inversion
constexpr uint32_t Crc(const char* s) {
    uint32_t c = 0xFFFFFFFF;
    for (; *s; s++) {
        char ch = *s >= 'A' && *s <= 'Z' ? char(*s + 32) : *s;
        c ^= uint8_t(ch);
        for (int i = 0; i < 8; i++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return c;
}

// .qb tokens
enum : uint8_t {
    kEnd = 0x00, kEol = 0x01, kEolLine = 0x02, kOpen = 0x03, kClose = 0x04, kArrayOpen = 0x05, kArrayClose = 0x06,
    kEquals = 0x07, kName = 0x16, kInt = 0x17, kHex = 0x18, kFloat = 0x1A, kString = 0x1B, kLocalString = 0x1C,
    kVector = 0x1E, kPair = 0x1F, kScript = 0x23, kEndScript = 0x24, kEndIf = 0x28, kNameTable = 0x2B, kArg = 0x2D,
    kJump = 0x2E, kRandom = 0x2F, kRandom2 = 0x37, kRandomNoRepeat = 0x40, kRandomPermute = 0x41, kIf = 0x47,
    kElse = 0x48, kShortJump = 0x49,
};

// a token's length at p, 0 for one this reader does not know
size_t TokenSize(const uint8_t* p) {
    auto u32 = [&](size_t at) { uint32_t v; std::memcpy(&v, p + at, 4); return v; };
    switch (p[0]) {
        case kName: case kInt: case kHex: case kFloat: case kJump: case kEolLine: return 5;
        case kString: case kLocalString: return 5 + u32(1);
        case kVector: return 13;
        case kPair: return 9;
        case kIf: case kElse: case kShortJump: return 3;
        case kRandom: case kRandom2: case kRandomNoRepeat: case kRandomPermute: return 5 + u32(1) * 6;
        default: return p[0] <= 0x49 ? 1 : 0;
    }
}

// writes script tokens
struct Qb {
    std::vector<uint8_t> b;
    std::vector<size_t> ifs;  // offset fields of the open ifs and elses
    Qb& Op(uint8_t t) { b.push_back(t); return *this; }
    Qb& U32(uint32_t v) { b.insert(b.end(), reinterpret_cast<uint8_t*>(&v), reinterpret_cast<uint8_t*>(&v) + 4); return *this; }
    Qb& Name(const char* n) { return Op(kName).U32(Crc(n)); }
    Qb& Int(int v) { return Op(kInt).U32(uint32_t(v)); }
    Qb& Str(const char* s) {
        Op(kString).U32(uint32_t(std::strlen(s) + 1));
        b.insert(b.end(), s, s + std::strlen(s) + 1);
        return *this;
    }
    Qb& Float(float v) { Op(kFloat); uint32_t u; std::memcpy(&u, &v, 4); return U32(u); }
    Qb& Pair(float x, float y) { Op(kPair); uint32_t u[2]; std::memcpy(&u[0], &x, 4); std::memcpy(&u[1], &y, 4); return U32(u[0]).U32(u[1]); }
    Qb& Arg(const char* n) { return Op(kArg).Name(n); }                    // <n>
    Qb& Set(const char* n) { return Name(n).Op(kEquals); }                 // n =
    Qb& Eol() { return Op(kEol); }
    Qb& Call(const char* n) { return Eol().Name(n); }                      // a new line calling n
    Qb& Begin(const char* n) { return Eol().Op(kScript).Name(n); }
    Qb& Finish() { return Eol().Op(kEndScript); }
    // if and else carry the distance from their offset field to just past the matching else or endif
    void Offset() { ifs.push_back(b.size()); Op(0).Op(0); }
    void Patch() {
        size_t at = ifs.back();
        ifs.pop_back();
        uint16_t distance = uint16_t(b.size() - at);
        std::memcpy(&b[at], &distance, 2);
    }
    Qb& If() { Eol().Op(kIf); Offset(); return *this; }
    Qb& Else() { Eol().Op(kElse); size_t open = ifs.back(); ifs.pop_back(); Offset(); ifs.push_back(open); Patch(); return *this; }
    Qb& EndIf() { Eol().Op(kEndIf); Patch(); return *this; }
};

// the menu entries added to the game's menus, in the language the game plays in (it has English, French and German;
// its fonts have no accented capitals)
const char* Tr(const char* english, const char* french, const char* german) {
    uint32_t language = app::ConsoleLanguage();
    return language == 4 ? french : language == 3 ? german : english;
}

std::string RowId(int row) { return "recomp_row_" + std::to_string(row); }
std::string CheatId(int cheat) { return "recomp_cheat_" + std::to_string(cheat); }
const char* CheatsTitle() { return Tr("CHEATS", "CODES", "CHEATS"); }
const char* CheatValue(int cheat) {
    const std::vector<cheats::Cheat>& all = cheats::All();
    bool on = cheat >= 0 && cheat < int(all.size()) && all[cheat].on;
    return on ? Tr("On", "Oui", "An") : Tr("Off", "Non", "Aus");
}

// the scripts the options file gains
std::vector<uint8_t> MenuScripts() {
    Qb q;
    q.Begin("create_recomp_menu");
    q.If().Name("ScreenElementExists").Set("id").Name("current_menu_anchor");
    q.Call("DestroyScreenElement").Set("id").Name("current_menu_anchor");
    q.EndIf();
    // a scrolling page, as the game's Cheats page is: the rows are more than the screen holds
    q.Call("make_new_themed_scrolling_menu").Set("title").Str(Tr("RECOMP SETTINGS", "PARAMETRES RECOMP", "RECOMP EINSTELLUNGEN"));
    q.Set("dims").Pair(600, 237).Set("pos").Pair(229, 80).Set("right_bracket_z").Int(1);
    q.Call("create_helper_text").Op(kOpen).Set("helper_text_elements").Op(kArrayOpen);
    for (const char* text : {"\\b7/\\b4 = Select", "\\m1 = Back", "\\m0 = Change", "\\b6/\\b5 = Adjust"})
        q.Op(kOpen).Set("text").Str(text).Op(kClose);
    q.Op(kArrayClose).Op(kClose);
    q.Call("SetScreenElementProps").Op(kOpen).Set("id").Name("sub_menu").Set("event_handlers").Op(kArrayOpen);
    q.Op(kOpen).Name("pad_back").Name("generic_menu_pad_back").Set("params").Op(kOpen);
    q.Set("callback").Name("recomp_menu_exit").Op(kClose).Op(kClose).Op(kArrayClose).Name("replace_handlers").Op(kClose);
    for (int row = 0; row < recomp::Rows(); row++) {
        std::string id = RowId(row);
        q.Call("PrintMemInfo").Set("recomp_get").Int(row);
        q.Call("theme_menu_add_item").Op(kOpen).Set("text").Str(recomp::Label(row));
        q.Set("extra_text").Arg("recomp_text").Set("id").Name(id.c_str());
        q.Name("no_bg").Set("highlight_bar_scale").Pair(2.8f, 0.8f);
        q.Set("pad_choose_script").Name("recomp_step").Set("pad_choose_params").Op(kOpen);
        q.Set("row").Int(row).Set("id").Name(id.c_str()).Set("dir").Int(0).Op(kClose).Op(kClose);
        if (!recomp::Slider(row)) continue;
        // a slider: left and right move it, as the game's volume rows do
        q.Call("SetScreenElementProps").Op(kOpen).Set("id").Name(id.c_str()).Set("event_handlers").Op(kArrayOpen);
        for (int dir : {-1, 1}) {
            q.Op(kOpen).Name(dir < 0 ? "pad_left" : "pad_right").Name("recomp_step").Set("params").Op(kOpen);
            q.Set("row").Int(row).Set("id").Name(id.c_str()).Set("dir").Int(dir).Op(kClose).Op(kClose);
        }
        q.Op(kArrayClose).Name("replace_handlers").Op(kClose);
    }
    q.Call("theme_menu_add_item").Set("text").Str(Tr("Default", "Par defaut", "Standard")).Set("id").Name("recomp_default_item");
    q.Set("pad_choose_script").Name("recomp_default").Name("no_bg").Set("highlight_bar_scale").Pair(2.8f, 0.8f);
    q.Call("theme_menu_add_item").Set("text").Str(Tr("Done", "Terminer", "Fertig")).Set("id").Name("menu_done");
    q.Set("pad_choose_script").Name("recomp_menu_exit").Name("no_bg").Set("highlight_bar_scale").Pair(2.8f, 0.8f);
    q.Call("finish_themed_scrolling_menu").Set("bg_width").Int(4).Set("time").Float(0.2f);
    q.Finish();

    // a chosen row: the next value, shown in the row's value text; an aspect change sets the game's screen mode
    q.Begin("recomp_step");
    q.Call("PrintMemInfo").Set("recomp_step").Arg("row").Set("recomp_dir").Arg("dir");
    q.Call("SetScreenElementProps").Set("id").Op(kOpen).Arg("id").Set("child").Int(3).Op(kClose);
    q.Set("text").Arg("recomp_text");
    q.If().Name("PrintMemInfo").Set("recomp_ask").Int(0);  // the row was the aspect
    q.If().Name("PrintMemInfo").Set("recomp_ask").Int(1);  // the picture is now 16:9
    q.Call("screen_setup_widescreen");
    q.Else();
    q.Call("screen_setup_standard");
    q.EndIf();
    q.EndIf();
    q.Finish();

    // Default: every setting as on a first run, each row's value text shown again, the game's screen mode set
    q.Begin("recomp_default");
    q.Call("PrintMemInfo").Set("recomp_default").Int(1);
    for (int row = 0; row < recomp::Rows(); row++) {
        q.Call("PrintMemInfo").Set("recomp_get").Int(row);
        q.Call("SetScreenElementProps").Set("id").Op(kOpen).Name(RowId(row).c_str()).Set("child").Int(3).Op(kClose);
        q.Set("text").Arg("recomp_text");
    }
    q.If().Name("PrintMemInfo").Set("recomp_ask").Int(1);
    q.Call("screen_setup_widescreen");
    q.Else();
    q.Call("screen_setup_standard");
    q.EndIf();
    q.Finish();

    // The Cheats page, in place of the game's code entry screen: a row for each cheat, On or Off
    q.Begin("create_recomp_cheats_menu");
    q.If().Name("ScreenElementExists").Set("id").Name("current_menu_anchor");
    q.Call("DestroyScreenElement").Set("id").Name("current_menu_anchor");
    q.EndIf();
    q.Call("make_new_themed_scrolling_menu").Set("title").Str(CheatsTitle());
    q.Set("dims").Pair(600, 237).Set("pos").Pair(229, 80).Set("right_bracket_z").Int(1);
    q.Call("create_helper_text").Op(kOpen).Set("helper_text_elements").Op(kArrayOpen);
    for (const char* text : {"\\b7/\\b4 = Select", "\\m1 = Back", "\\m0 = Toggle"})
        q.Op(kOpen).Set("text").Str(text).Op(kClose);
    q.Op(kArrayClose).Op(kClose);
    q.Call("SetScreenElementProps").Op(kOpen).Set("id").Name("sub_menu").Set("event_handlers").Op(kArrayOpen);
    q.Op(kOpen).Name("pad_back").Name("generic_menu_pad_back").Set("params").Op(kOpen);
    q.Set("callback").Name("recomp_menu_exit").Op(kClose).Op(kClose).Op(kArrayClose).Name("replace_handlers").Op(kClose);
    for (int cheat = 0; cheat < int(cheats::All().size()); cheat++) {
        const cheats::Cheat& c = cheats::All()[cheat];
        std::string id = CheatId(cheat);
        q.Call("PrintMemInfo").Set("recomp_cheat_get").Int(cheat);
        q.Call("theme_menu_add_item").Op(kOpen).Set("text").Str(Tr(c.english, c.french, c.german));
        q.Set("extra_text").Arg("recomp_text").Set("id").Name(id.c_str());
        q.Name("no_bg").Set("highlight_bar_scale").Pair(2.8f, 0.8f);
        q.Set("pad_choose_script").Name("recomp_cheat_step").Set("pad_choose_params").Op(kOpen);
        q.Set("cheat").Int(cheat).Set("id").Name(id.c_str()).Op(kClose).Op(kClose);
    }
    q.Call("theme_menu_add_item").Set("text").Str(Tr("Done", "Terminer", "Fertig")).Set("id").Name("menu_done");
    q.Set("pad_choose_script").Name("recomp_menu_exit").Name("no_bg").Set("highlight_bar_scale").Pair(2.8f, 0.8f);
    q.Call("finish_themed_scrolling_menu").Set("bg_width").Int(4).Set("time").Float(0.2f);
    q.Finish();

    // a chosen cheat: switched, the new state shown in the row's value text
    q.Begin("recomp_cheat_step");
    q.Call("PrintMemInfo").Set("recomp_cheat_step").Arg("cheat");
    q.Call("SetScreenElementProps").Set("id").Op(kOpen).Arg("id").Set("child").Int(3).Op(kClose);
    q.Set("text").Arg("recomp_text");
    q.Finish();

    // Quit Game: closes the window as its close button does
    q.Begin("recomp_quit");
    q.Call("PrintMemInfo").Set("recomp_quit").Int(1);
    q.Finish();

    // back to the options menu the page came from, as the Display Options page does
    q.Begin("recomp_menu_exit");
    q.Call("display_options_exit");
    q.Finish();
    q.Eol();
    return q.b;
}

// the item a menu gains
std::vector<uint8_t> PauseItem() {
    Qb q;
    q.Call("add_roundbar_menu_item").Set("text").Str(Tr("RECOMP SETTINGS", "PARAMETRES RECOMP", "RECOMP EINSTELLUNGEN")).Set("id").Name("menu_recomp");
    q.Set("pad_choose_script").Name("create_recomp_menu");
    q.Call("add_roundbar_menu_item").Set("text").Str(Tr("CHEAT CODES", "CODES DE TRICHE", "CHEAT-CODES")).Set("id").Name("menu_recomp_cheats");
    q.Set("pad_choose_script").Name("create_recomp_cheats_menu");
    q.Call("add_roundbar_menu_item").Set("text").Str(Tr("QUIT GAME", "QUITTER LE JEU", "SPIEL BEENDEN")).Set("id").Name("menu_recomp_quit");
    q.Set("pad_choose_script").Name("recomp_quit");
    return q.b;
}
std::vector<uint8_t> MainMenuItem() {
    Qb q;
    q.Call("add_roundbar_menu_item").Op(kOpen).Set("text").Str(Tr("RECOMP SETTINGS", "PARAMETRES RECOMP", "RECOMP EINSTELLUNGEN")).Set("id").Name("options_recomp");
    q.Set("pad_choose_script").Name("options_menu_exit").Set("pad_choose_params").Op(kOpen);
    q.Set("new_menu_script").Name("create_recomp_menu").Op(kClose).Op(kClose);
    q.Call("add_roundbar_menu_item").Set("text").Str(Tr("QUIT GAME", "QUITTER LE JEU", "SPIEL BEENDEN")).Set("id").Name("options_recomp_quit");
    q.Set("pad_choose_script").Name("recomp_quit");
    return q.b;
}

// The file with item after the line that first names anchor (at brace depth 0 again), and scripts at the end of
// its code. Empty when the file does not read as expected.
std::vector<uint8_t> Patched(const uint8_t* qb, uint32_t anchor, const std::vector<uint8_t>& item,
                             const std::vector<uint8_t>& scripts) {
    constexpr size_t kMost = 4 << 20;
    size_t p = 0, item_at = 0, code_end = 0;
    int depth = 0;
    bool seen = false;
    while (p < kMost) {
        uint8_t t = qb[p];
        if (t == kEnd || t == kNameTable) {
            code_end = p;
            break;
        }
        if (t == kName) {
            uint32_t name;
            std::memcpy(&name, qb + p + 1, 4);
            seen |= name == anchor;
        }
        depth += t == kOpen ? 1 : t == kClose ? -1 : 0;
        if ((t == kEol || t == kEolLine) && seen && !item_at && depth == 0) item_at = p;
        size_t n = TokenSize(qb + p);
        if (!n) return {};
        p += n;
    }
    if (!code_end || (!item.empty() && !item_at)) return {};
    // the names table runs to the end token
    size_t end = code_end;
    while (end < kMost && qb[end] == kNameTable) end += 5 + std::strlen(reinterpret_cast<const char*>(qb + end + 5)) + 1;
    if (end >= kMost || qb[end] != kEnd) return {};
    std::vector<uint8_t> out;
    if (!item.empty()) {
        out.assign(qb, qb + item_at);
        out.insert(out.end(), item.begin(), item.end());
    } else {
        item_at = 0;
    }
    out.insert(out.end(), qb + item_at, qb + code_end);
    out.insert(out.end(), scripts.begin(), scripts.end());
    out.insert(out.end(), qb + code_end, qb + end + 1);
    return out;
}

// The main menu's two Cheat Codes entries open the on-screen keyboard, which hands the typed code to
// check_cheat_from_keyboard. They open the Cheats page instead: in each, the keyboard's name gives way to the page's.
// The number of entries changed.
int OpenCheatsPage(std::vector<uint8_t>& qb) {
    const uint32_t keyboard = Crc("create_onscreen_keyboard"), check = Crc("check_cheat_from_keyboard");
    const uint32_t page = Crc("create_recomp_cheats_menu");
    size_t p = 0, last_keyboard = 0;
    int changed = 0;
    while (p < qb.size()) {
        uint8_t t = qb[p];
        if (t == kEnd || t == kNameTable) break;
        if (t == kName) {
            uint32_t name;
            std::memcpy(&name, &qb[p + 1], 4);
            if (name == keyboard) last_keyboard = p;
            if (name == check && last_keyboard) {
                std::memcpy(&qb[last_keyboard + 1], &page, 4);
                last_keyboard = 0;
                changed++;
            }
        }
        size_t n = TokenSize(&qb[p]);
        if (!n) break;
        p += n;
    }
    return changed;
}

bool EndsWith(const std::string& s, const char* tail) {
    size_t n = std::strlen(tail);
    return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
}

uint32_t Scratch() {
    static uint32_t va = mem::AllocSystem(256);
    return va;
}

// CStruct::GetInteger(name) on params
bool GetInteger(X86Context& ctx, uint32_t params, uint32_t name, int& value) {
    uint32_t ecx = ctx.ecx;
    ctx.ecx = params;
    bool found = CallGuest(ctx, kStructGetInteger, {name, Scratch(), 0}) & 0xFF;
    ctx.ecx = ecx;
    value = int(R32(Scratch()));
    return found;
}

int g_stepped = -1;  // the row of the last step

}  // namespace

// the script file parser: (file name, tokens, ...), cdecl
X86_EXTERN_FUNC(__imp__sub_0003AE00);
X86_FUNC(sub_0003AE00) {
    static std::unordered_map<std::string, uint32_t> files;  // the patched copies, kept for the reloads
    uint32_t name_va = R32(ctx.esp + 4), data = R32(ctx.esp + 8);
    std::string name = name_va ? static_cast<const char*>(HostPtr(name_va)) : "";
    for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
    bool pause = EndsWith(name, "gamemenu_options.qb"), main_menu = EndsWith(name, "mainmenu_options.qb");
    if (data && (pause || main_menu)) {
        uint32_t& copy = files[name];
        if (!copy) {
            const uint8_t* qb = static_cast<const uint8_t*>(HostPtr(data));
            std::vector<uint8_t> out = pause ? Patched(qb, Crc("launch_display_options_menu"), PauseItem(), MenuScripts())
                                             : Patched(qb, Crc("create_gamesettings_menu"), MainMenuItem(), {});
            if (out.empty()) {
                LOGE("recomp menu: %s does not read as expected, left as it is", name.c_str());
            } else {
                if (main_menu && OpenCheatsPage(out) != 2)
                    LOGE("recomp menu: the Cheat Codes entries of %s do not read as expected", name.c_str());
                copy = mem::AllocSystem(uint32_t(out.size()));
                std::memcpy(HostPtr(copy), out.data(), out.size());
                LOGR("recomp menu: added to %s", name.c_str());
            }
        }
        if (copy) W32(ctx.esp + 8, copy);
    }
    __imp__sub_0003AE00(ctx, base);
}

// PrintMemInfo(params, script), cdecl
X86_EXTERN_FUNC(__imp__sub_000A07A0);
X86_FUNC(sub_000A07A0) {
    uint32_t params = R32(ctx.esp + 4), script = R32(ctx.esp + 8);
    int value = 0;
    if (params && script) {
        bool get = GetInteger(ctx, params, Crc("recomp_get"), value);
        bool step = !get && GetInteger(ctx, params, Crc("recomp_step"), value);
        if (get || step) {
            if (step) {
                int dir = 0;
                GetInteger(ctx, params, Crc("recomp_dir"), dir);
                recomp::Step(value, dir);
                g_stepped = value;
            }
            std::string text = recomp::Value(value);
            std::memcpy(HostPtr(Scratch() + 16), text.c_str(), text.size() + 1);
            uint32_t ecx = ctx.ecx;
            ctx.ecx = R32(script + kScriptParams);
            CallGuest(ctx, kStructAddString, {Crc("recomp_text"), Scratch() + 16});
            ctx.ecx = ecx;
            return Return(ctx, 1, 0);
        }
        bool cheat_get = GetInteger(ctx, params, Crc("recomp_cheat_get"), value);
        bool cheat_step = !cheat_get && GetInteger(ctx, params, Crc("recomp_cheat_step"), value);
        if (cheat_get || cheat_step) {
            if (cheat_step) {
                cheats::Toggle(value);
                LOGR("recomp menu: cheat %d %s", value, CheatValue(value));
            }
            const char* text = CheatValue(value);
            std::memcpy(HostPtr(Scratch() + 16), text, std::strlen(text) + 1);
            uint32_t ecx = ctx.ecx;
            ctx.ecx = R32(script + kScriptParams);
            CallGuest(ctx, kStructAddString, {Crc("recomp_text"), Scratch() + 16});
            ctx.ecx = ecx;
            return Return(ctx, 1, 0);
        }
        if (GetInteger(ctx, params, Crc("recomp_default"), value)) {
            LOGR("recomp menu: Default");
            recomp::Reset();
            return Return(ctx, 1, 0);
        }
        if (GetInteger(ctx, params, Crc("recomp_quit"), value)) {
            LOGR("recomp menu: Quit Game");
#ifdef _WIN32
            PostMessageW(static_cast<HWND>(app::Window()), WM_CLOSE, 0, 0);
#else
            app::Quit();
#endif
            return Return(ctx, 1, 0);
        }
        if (GetInteger(ctx, params, Crc("recomp_ask"), value)) {
            bool yes = value == 0 ? g_stepped == recomp::kAspectRow : app::Widescreen();
            return Return(ctx, yes, 0);
        }
    }
    __imp__sub_000A07A0(ctx, base);
}

