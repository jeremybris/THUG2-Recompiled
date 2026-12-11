// Hooks for default.xbe. A strong definition replaces the recompiled function at that address; __imp__sub_XXXXXXXX
// is the original.
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <string>
#include <unordered_set>

#include "common/options.h"
#include "core/log.h"
#include "xdk/hle.h"

using namespace kernel;

// BinkOpen(name, flags), stdcall. The movie player 0x5B2E0 blocks until the film ends or a pad button goes down and
// treats a failed open as a film that is over, so the boot films are skipped by failing their open: each one once,
// since the game can show the intro again later.
X86_EXTERN_FUNC(__imp__sub_00233EF0);
X86_FUNC(sub_00233EF0) {
    static std::unordered_set<std::string> skipped;
    static constexpr const char* kBootFilms[] = {"atvi.bik", "nslogo.bik", "intro.bik", "introf.bik"};
    uint32_t name_va = R32(ctx.esp + 4);
    if (game::skip_intros && name_va) {
        std::string name = static_cast<const char*>(HostPtr(name_va));
        for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
        size_t slash = name.find_last_of("\\/");
        std::string file = slash == std::string::npos ? name : name.substr(slash + 1);
        for (const char* film : kBootFilms) {
            if (file == film && skipped.insert(file).second) {
                LOGR("skip_intros: %s not played", file.c_str());
                return Return(ctx, 0, 2);
            }
        }
    }
    __imp__sub_00233EF0(ctx, base);
}

// The game's frame timer (once per frame from the main loop). It counts the vertical blanks each of the last four
// frames took and makes their average the frame ratio that scales all movement, but never below 1.0: on the console
// a frame cannot take less than one blank. Above 60 fps frames do, and the game ran fast in proportion. Here the
// ratio is the measured frame time in blanks whenever that is below 1.
X86_EXTERN_FUNC(__imp__sub_001BF8C0);
X86_FUNC(sub_001BF8C0) {
    using clock = std::chrono::steady_clock;
    constexpr uint32_t kFrameRatio = 0x3A0AA8;        // float, clamped to 1.0 by the game
    constexpr uint32_t kFrameRatioDouble = 0x3A0AB0;  // double, the same average
    constexpr double kBlankSeconds = 1.0 / 60.0;
    constexpr double kMaxBlanks = 4.0;  // the game's own limit for one frame
    static clock::time_point last = clock::now();
    static double history[4] = {1.0, 1.0, 1.0, 1.0};
    static int at = 0;

    __imp__sub_001BF8C0(ctx, base);

    clock::time_point now = clock::now();
    double blanks = std::chrono::duration<double>(now - last).count() / kBlankSeconds;
    last = now;
    history[at++ & 3] = std::min(blanks, kMaxBlanks);
    double ratio = (history[0] + history[1] + history[2] + history[3]) * 0.25;
    if (ratio >= 1.0) return;
    float f = float(ratio);
    std::memcpy(HostPtr(kFrameRatio), &f, sizeof(f));
    std::memcpy(HostPtr(kFrameRatioDouble), &ratio, sizeof(ratio));
}
