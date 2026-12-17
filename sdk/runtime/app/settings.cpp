// the settings file beside the exe
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cwctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

#include <toml++/toml.hpp>

#include "app/app.h"
#include "audio/audio.h"
#include "core/log.h"
#include "gpu/backend.h"

namespace app {

namespace {

const char* kModes[] = {"fullscreen", "borderless", "windowed"};
// by Renderer
const char* kRenderers[] = {"d3d11", "d3d12", "vulkan"};

// settings files before the renderer key had direct3d = 11 or 12
Renderer ParseRenderer(const toml::table& t, Renderer fallback) {
    std::string name = t["renderer"].value_or(std::string());
    for (uint32_t i = 0; i < std::size(kRenderers); i++) {
        if (name == kRenderers[i]) return Renderer(i);
    }
    if (auto old = t["direct3d"].value<int64_t>()) return *old == 11 ? Renderer::D3D11 : Renderer::D3D12;
    return fallback;
}

std::filesystem::path File() { return DataDir() / kGame.settings; }

}  // namespace

// Wine and Proton run Vulkan natively and Direct3D through a translation layer
Renderer DefaultRenderer() {
#ifndef _WIN32
    return Renderer::Vulkan;  // local patch, Linux
#else
    if (GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version")) return Renderer::Vulkan;
    return gpu::D3D12Supported() ? Renderer::D3D12 : Renderer::D3D11;
#endif
}

Settings& Get() {
    static Settings s;
    return s;
}

// local patch: the ten most spoken languages (Ethnologue, total speakers) and German. The console knows English,
// Japanese, German, French, Spanish, Italian, Korean, Chinese and Portuguese as 1 to 9.
const std::vector<Language>& Languages() {
    static const std::vector<Language> list = {
        {"en", "English", 1},  {"zh", "Chinese", 8},    {"hi", "Hindi", 0},   {"es", "Spanish", 5},
        {"ar", "Arabic", 0},   {"fr", "French", 4},     {"bn", "Bengali", 0}, {"pt", "Portuguese", 9},
        {"ru", "Russian", 0},  {"id", "Indonesian", 0}, {"de", "German", 3},
    };
    return list;
}

const Language& LanguageOf(const std::string& code) {
    for (const Language& l : Languages())
        if (code == l.code) return l;
    return Languages().front();
}

std::string SystemLanguage() {
    std::string code;
#ifdef _WIN32
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    ULONG count = 0, size = 0;
    // the display language the user picked, before the regional format's
    std::vector<wchar_t> preferred;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) && size) {
        preferred.resize(size);
        if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, preferred.data(), &size) && count)
            wcsncpy_s(name, preferred.data(), _TRUNCATE);
    }
    if (!name[0]) GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH);
    for (const wchar_t* c = name; *c && *c != L'-' && *c != L'_'; c++) code += char(towlower(*c));
#else
    // as gettext reads them: LANGUAGE's first entry, then LC_ALL, LC_MESSAGES, LANG
    const char* name = nullptr;
    for (const char* var : {"LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"}) {
        name = std::getenv(var);
        if (name && *name) break;
    }
    for (const char* c = name ? name : ""; *c && *c != '_' && *c != '.' && *c != ':' && *c != '@' && *c != '-'; c++)
        code += char(std::tolower(static_cast<unsigned char>(*c)));
#endif
    return LanguageOf(code).code;
}

uint32_t ConsoleLanguage() {
    static const uint32_t language = [] {
        const Language& l = LanguageOf(Get().language);
        LOGR("Console language: %s%s", l.name, l.console ? "" : " (the console has none, reported as English)");
        return l.console ? l.console : 1u;
    }();
    return language;
}

void Load() {
    Settings& s = Get();
    toml::table t;
    try {
        t = toml::parse_file(File().string());
    } catch (...) {
    }
    std::string mode = t["display_mode"].value_or(std::string(kModes[uint32_t(s.display_mode)]));
    for (uint32_t i = 0; i < 3; i++)
        if (mode == kModes[i]) s.display_mode = DisplayMode(i);
    s.width = t["width"].value_or(s.width);
    s.height = t["height"].value_or(s.height);
    s.render_percent = t["render_percent"].value_or(s.render_percent);
    s.aspect = std::min(t["aspect"].value_or(s.aspect), 2u);
    s.hdr = t["hdr"].value_or(s.hdr);
    s.hdr_paper = std::clamp(t["hdr_paper_white"].value_or(s.hdr_paper), 80u, 500u);
    s.hdr_peak = std::clamp(t["hdr_peak"].value_or(s.hdr_peak), 400u, 4000u);
    s.fps_cap = t["fps_cap"].value_or(s.fps_cap);
    s.vsync = t["vsync"].value_or(s.vsync);
    s.aniso = t["anisotropic_filtering"].value_or(s.aniso);
    s.renderer = ParseRenderer(t, s.renderer);
    s.custom_textures = t["custom_textures"].value_or(s.custom_textures);
    s.dump_textures = t["dump_textures"].value_or(s.dump_textures);
    s.texture_dump_format = std::min(t["texture_dump_format"].value_or(s.texture_dump_format), 1u);
    s.join_ip = t["join_ip"].value_or(s.join_ip);
    // local patch: a first start, or a settings file from before the language setting, takes the computer's language
    // and keeps it from then on
    bool pick_language = !t["language"].is_string();
    s.language = pick_language ? SystemLanguage() : LanguageOf(t["language"].value_or(std::string())).code;
    s.audio_output = std::min(t["audio_output"].value_or(s.audio_output), audio::kOutputMono);
    for (const Option& o : kGame.options) {
        if (o.flag) *o.flag = t[o.key].value_or(*o.flag);
        else *o.value = t[o.key].value_or(*o.value);
    }
    if (kGame.load) kGame.load(&t);
    audio::SetOutputMode(s.audio_output);
    if (pick_language) Save();
}

namespace {

toml::table Table() {
    const Settings& s = Get();
    toml::table t{{"display_mode", kModes[uint32_t(s.display_mode)]},
                  {"width", int64_t(s.width)},
                  {"height", int64_t(s.height)},
                  {"render_percent", int64_t(s.render_percent)},
                  {"aspect", int64_t(s.aspect)},
                  {"hdr", s.hdr},
                  {"hdr_paper_white", int64_t(s.hdr_paper)},
                  {"hdr_peak", int64_t(s.hdr_peak)},
                  {"fps_cap", int64_t(s.fps_cap)},
                  {"vsync", s.vsync},
                  {"anisotropic_filtering", int64_t(s.aniso)},
                  {"renderer", kRenderers[uint32_t(s.renderer)]},
                  {"custom_textures", s.custom_textures},
                  {"dump_textures", s.dump_textures},
                  {"texture_dump_format", int64_t(s.texture_dump_format)},
                  {"join_ip", s.join_ip},
                  {"audio_output", int64_t(s.audio_output)},
                  {"language", s.language}};
    for (const Option& o : kGame.options) {
        if (o.flag) t.insert(o.key, *o.flag);
        else t.insert(o.key, int64_t(*o.value));
    }
    if (kGame.save) kGame.save(&t);
    return t;
}

}  // namespace

// written beside the real file and renamed over it, so a crash mid save keeps the old settings
void Save() {
    std::filesystem::path tmp = File();
    tmp += ".tmp";
    std::ofstream f(tmp);
    f << Table() << "\n";
    f.close();
#ifdef _WIN32
    if (f) MoveFileExW(tmp.c_str(), File().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
    std::error_code ec;
    if (f) std::filesystem::rename(tmp, File(), ec);
#endif
}

void LogSettings() {
    std::ostringstream text;
    text << Table();
    std::istringstream lines(text.str());
    LOGR("Settings:");
    for (std::string line; std::getline(lines, line);)
        if (!line.empty()) LOGR("  %s", line.c_str());
}

#ifdef _WIN32
Mode Desktop() {
    HMONITOR mon = MonitorFromWindow(static_cast<HWND>(Window()), MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (GetMonitorInfoW(mon, &mi) && EnumDisplaySettingsW(mi.szDevice, ENUM_REGISTRY_SETTINGS, &dm))
        return {dm.dmPelsWidth, dm.dmPelsHeight};
    return {uint32_t(GetSystemMetrics(SM_CXSCREEN)), uint32_t(GetSystemMetrics(SM_CYSCREEN))};
}
#endif

Mode Output() {
    const Settings& s = Get();
    if (s.width && s.height) return {s.width, s.height};
    return Desktop();
}

// Output for every frame: the desktop mode lookup reads the registry, so it runs again only when the resolution
// setting or the window's monitor changes
#ifndef _WIN32
// local patch, Linux: the desktop mode is asked again each second
Mode CachedOutput() {
    static std::mutex lock;
    static Mode mode{};
    static std::chrono::steady_clock::time_point next{};
    static uint32_t width = 0, height = 0;
    const Settings& s = Get();
    auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> guard(lock);
    if (now >= next || s.width != width || s.height != height || !mode.height) {
        next = now + std::chrono::seconds(1);
        width = s.width;
        height = s.height;
        mode = Output();
    }
    return mode;
}
#else
Mode CachedOutput() {
    struct Key {
        uint32_t width;
        uint32_t height;
        HMONITOR monitor;
        bool operator==(const Key&) const = default;
    };
    static std::mutex lock;
    static Key key{};
    static Mode mode{};
    const Settings& s = Get();
    Key now{s.width, s.height, MonitorFromWindow(static_cast<HWND>(Window()), MONITOR_DEFAULTTOPRIMARY)};
    std::lock_guard<std::mutex> guard(lock);
    if (!(now == key) || !mode.height) {
        key = now;
        mode = Output();
    }
    return mode;
}
#endif

// asked per frame and per HUD quad: CachedOutput costs a monitor lookup, the registry only on a change
bool Widescreen() {
    if (uint32_t aspect = Get().aspect) return aspect == 2;  // local patch: the aspect setting overrides
    Mode m = CachedOutput();
    return m.width * 2 >= m.height * 3;  // 3:2 or wider
}

float RenderScale(uint32_t guest_height) {
    float h = CachedOutput().height * (Get().render_percent / 100.0f);
    return guest_height ? std::max(h / guest_height, 0.1f) : 1.0f;
}

}  // namespace app
