#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <utility>
#include <vector>

#include "app/app.h"
#include "audio/audio.h"
#include "common/cheats.h"
#include "common/options.h"
#include "common/recomp_menu.h"

namespace recomp {

namespace {

const char* const kLabels[] = {"Window:", "Resolution:", "Render Scale:", "Aspect Ratio:", "VSync:",
                               "Frame Limit:", "Filtering:", "Audio:",       "Skip Intros:",
                               "Language:",    "HDR:",       "Paper White:", "Peak Brightness:"};
constexpr int kLanguageRow = 9, kHdrRow = 10, kPaperRow = 11, kPeakRow = 12;
constexpr uint32_t kPaperMin = 80, kPaperMax = 500, kPaperStep = 10;   // nits
constexpr uint32_t kPeakMin = 400, kPeakMax = 4000, kPeakStep = 100;  // nits

// a slider's next value: dir 0 steps up and wraps
uint32_t Slide(uint32_t now, int dir, uint32_t lo, uint32_t hi, uint32_t step) {
    if (dir < 0) return now >= lo + step ? now - step : lo;
    if (now + step <= hi) return now + step;
    return dir ? hi : lo;
}
const uint32_t kFpsCaps[] = {30, 60, 120, app::kFpsCapRefresh, 0};  // then the monitor's rate, then none
const uint32_t kScales[] = {50, 75, 100, 150, 200};
const uint32_t kAniso[] = {0, 2, 4, 8, 16};

// the monitor's modes from 640x480 up, each size once, smallest first; {0, 0}, the desktop's own, leads
std::vector<std::pair<uint32_t, uint32_t>> Modes() {
    std::vector<std::pair<uint32_t, uint32_t>> modes;
#ifndef _WIN32
    for (const app::Mode& m : app::DisplayModes())
        if (m.width >= 640 && m.height >= 480 && std::find(modes.begin(), modes.end(), std::make_pair(m.width, m.height)) == modes.end())
            modes.push_back({m.width, m.height});
#else
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromWindow(static_cast<HWND>(app::Window()), MONITOR_DEFAULTTOPRIMARY), &mi);
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    for (DWORD i = 0; EnumDisplaySettingsW(mi.szDevice, i, &dm); i++) {
        std::pair<uint32_t, uint32_t> m{dm.dmPelsWidth, dm.dmPelsHeight};
        if (m.first >= 640 && m.second >= 480 && std::find(modes.begin(), modes.end(), m) == modes.end())
            modes.push_back(m);
    }
#endif
    std::sort(modes.begin(), modes.end());
    modes.insert(modes.begin(), {0, 0});
    return modes;
}

// the entry after the current one, the first when the current one is not in the list
template <typename T, size_t N>
T Next(const T (&list)[N], T now) {
    const T* at = std::find(std::begin(list), std::end(list), now);
    return at == std::end(list) || at + 1 == std::end(list) ? list[0] : at[1];
}

}  // namespace

int Rows() { return int(std::size(kLabels)); }
const char* Label(int row) { return row >= 0 && row < Rows() ? kLabels[row] : ""; }

std::string Value(int row) {
    const app::Settings& s = app::Get();
    char text[32] = "";
    switch (row) {
        case 0: {
            static const char* const kModes[] = {"Fullscreen", "Borderless", "Windowed"};
            return kModes[std::min(uint32_t(s.display_mode), 2u)];
        }
        case 1:
            if (!s.width || !s.height) return "Desktop";
            snprintf(text, sizeof(text), "%ux%u", s.width, s.height);
            return text;
        case 2:
            snprintf(text, sizeof(text), "%u%%", s.render_percent);
            return text;
        case 3: {
            static const char* const kAspects[] = {"Auto", "4:3", "16:9"};
            return kAspects[std::min(s.aspect, 2u)];
        }
        case 4: return s.vsync ? "On" : "Off";
        case 5:
            if (!s.fps_cap) return "Off";
            if (s.fps_cap == app::kFpsCapRefresh) return "Display";
            snprintf(text, sizeof(text), "%u", s.fps_cap);
            return text;
        case 6:
            if (!s.aniso) return "Game";
            snprintf(text, sizeof(text), "%ux", s.aniso);
            return text;
        case 7: {
            static const char* const kOutputs[] = {"Auto", "Stereo", "Surround", "Mono"};
            return kOutputs[std::min(s.audio_output, 3u)];
        }
        case 8: return game::skip_intros ? "On" : "Off";
        case kLanguageRow: {
            // the game reads the console's language once, as it starts
            const app::Language& picked = app::LanguageOf(s.language);
            bool playing = (picked.console ? picked.console : 1u) == app::ConsoleLanguage();
            return std::string(picked.name) + (playing ? "" : " (Restart)");
        }
        case kHdrRow:
            if (!s.hdr) return "Off";
            return app::hdr_display.load() ? "On" : "On (Windows HDR Is Off)";
        case kPaperRow:
            snprintf(text, sizeof(text), "%u nits", s.hdr_paper);
            return text;
        case kPeakRow:
            snprintf(text, sizeof(text), "%u nits", s.hdr_peak);
            return text;
    }
    return "";
}

bool Slider(int row) { return row == kLanguageRow || row == kPaperRow || row == kPeakRow; }

void Step(int row, int dir) {
    app::Settings& s = app::Get();
    switch (row) {
        case 0:
            s.display_mode = app::DisplayMode((uint32_t(s.display_mode) + 1) % 3);
            app::ApplyDisplay();
            break;
        case 1: {
            auto modes = Modes();
            auto at = std::find(modes.begin(), modes.end(), std::make_pair(s.width, s.height));
            auto next = at == modes.end() || at + 1 == modes.end() ? modes.begin() : at + 1;
            s.width = next->first;
            s.height = next->second;
            app::ApplyDisplay();
            break;
        }
        case 2: s.render_percent = Next(kScales, s.render_percent); break;
        case 3: s.aspect = (s.aspect + 1) % 3; break;
        case 4: s.vsync = !s.vsync; break;
        case 5: s.fps_cap = Next(kFpsCaps, s.fps_cap); break;
        case 6: s.aniso = Next(kAniso, s.aniso); break;
        case 7:
            s.audio_output = (s.audio_output + 1) % 4;
            audio::SetOutputMode(s.audio_output);
            break;
        case 8: game::skip_intros = !game::skip_intros; break;
        case kLanguageRow: {
            // a list: left and right go through it both ways and wrap
            const std::vector<app::Language>& list = app::Languages();
            size_t at = size_t(&app::LanguageOf(s.language) - list.data());
            s.language = list[(at + (dir < 0 ? list.size() - 1 : 1)) % list.size()].code;
            break;
        }
        case kHdrRow: s.hdr = !s.hdr; break;
        case kPaperRow: s.hdr_paper = Slide(s.hdr_paper, dir, kPaperMin, kPaperMax, kPaperStep); break;
        case kPeakRow: s.hdr_peak = Slide(s.hdr_peak, dir, kPeakMin, kPeakMax, kPeakStep); break;
        default: return;
    }
    app::Save();
}

// the rows' settings as a first run has them
void Reset() {
    app::Settings& s = app::Get();
    const app::Settings fresh;
    s.display_mode = fresh.display_mode;
    s.width = fresh.width;
    s.height = fresh.height;
    s.render_percent = fresh.render_percent;
    s.aspect = fresh.aspect;
    s.vsync = fresh.vsync;
    s.fps_cap = fresh.fps_cap;
    s.aniso = fresh.aniso;
    s.audio_output = fresh.audio_output;
    s.hdr = fresh.hdr;
    s.hdr_paper = fresh.hdr_paper;
    s.hdr_peak = fresh.hdr_peak;
    s.language = app::SystemLanguage();  // as a first start picks it
    game::skip_intros = game::kSkipIntrosDefault;
    cheats::AllOff();
    audio::SetOutputMode(s.audio_output);
    app::ApplyDisplay();
    app::Save();
}

}  // namespace recomp
