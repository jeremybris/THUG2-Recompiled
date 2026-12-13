// local patch, Linux: the host as app/main.cpp is on Windows, with SDL for the window: window, event loop, crash
// report; the game is described by app::kGame. Also what app/splash.cpp, app/handover.cpp and app/system_info.cpp do
// there, as far as Linux has it.
#include <signal.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <clocale>
#include <cstring>
#include <ctime>
#include <fstream>
#include <string_view>
#include <thread>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <imgui.h>

#include <windows.h>

#include "app/app.h"
#include "core/input.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "image_symbols.h"
#include "kernel/kernel.h"

namespace app {

namespace {

SDL_Window* g_window = nullptr;
Uint32 g_apply_event = 0;  // a display apply asked for from another thread
// what other threads ask about the window and its display, kept by the window thread
std::atomic<uint32_t> g_pixels_w{1280}, g_pixels_h{720};
std::atomic<uint32_t> g_desktop_w{1920}, g_desktop_h{1080};
std::atomic<uint32_t> g_refresh{0};
std::atomic<bool> g_focused{true};
std::mutex g_modes_lock;
std::vector<Mode> g_modes;

const std::vector<std::string>& Arguments() {
    static const std::vector<std::string> args = [] {
        std::vector<std::string> list;
        std::ifstream line("/proc/self/cmdline", std::ios::binary);
        for (std::string arg; std::getline(line, arg, '\0');) list.push_back(arg);
        return list;
    }();
    return args;
}

// the window's display's facts for the other threads
void ReadDisplay() {
    SDL_DisplayID display = g_window ? SDL_GetDisplayForWindow(g_window) : SDL_GetPrimaryDisplay();
    if (!display) display = SDL_GetPrimaryDisplay();
    if (const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(display)) {
        float density = mode->pixel_density > 0 ? mode->pixel_density : 1.0f;
        g_desktop_w = uint32_t(float(mode->w) * density + 0.5f);
        g_desktop_h = uint32_t(float(mode->h) * density + 0.5f);
    }
    if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(display))
        g_refresh = mode->refresh_rate > 1.0f ? uint32_t(mode->refresh_rate + 0.5f) : 0;
    std::vector<Mode> modes;
    int count = 0;
    if (SDL_DisplayMode** list = SDL_GetFullscreenDisplayModes(display, &count)) {
        for (int i = 0; i < count; i++) {
            Mode m{uint32_t(list[i]->w), uint32_t(list[i]->h)};
            bool seen = std::any_of(modes.begin(), modes.end(), [&](const Mode& o) { return o.width == m.width && o.height == m.height; });
            if (!seen) modes.push_back(m);
        }
        SDL_free(list);
    }
    // a Wayland desktop lists its own mode only, and a window can have any size: the common sizes that fit join them
    constexpr Mode kCommon[] = {{640, 480},   {800, 600},   {1024, 768},  {1280, 720},  {1280, 960},  {1366, 768},
                                {1600, 900},  {1600, 1200}, {1920, 1080}, {1920, 1200}, {2560, 1440}, {2560, 1600},
                                {3440, 1440}, {3840, 2160}};
    for (const Mode& m : kCommon) {
        bool seen = std::any_of(modes.begin(), modes.end(), [&](const Mode& o) { return o.width == m.width && o.height == m.height; });
        if (!seen && m.width <= g_desktop_w && m.height <= g_desktop_h) modes.push_back(m);
    }
    std::lock_guard<std::mutex> lock(g_modes_lock);
    g_modes = std::move(modes);
}

void ReadPixels() {
    int w = 0, h = 0;
    if (g_window && SDL_GetWindowSizeInPixels(g_window, &w, &h)) {
        bool minimized = (SDL_GetWindowFlags(g_window) & SDL_WINDOW_MINIMIZED) != 0;
        g_pixels_w = minimized ? 0 : uint32_t(std::max(w, 0));
        g_pixels_h = minimized ? 0 : uint32_t(std::max(h, 0));
    }
}

// window thread only
void ApplyNow() {
    const Settings& s = Get();
    ReadDisplay();
    Mode out = Output();
    SDL_DisplayID display = SDL_GetDisplayForWindow(g_window);
    if (s.display_mode == DisplayMode::Windowed) {
        SDL_SetWindowFullscreen(g_window, false);
        SDL_SetWindowBordered(g_window, true);
        SDL_SetWindowSize(g_window, int(out.width), int(out.height));
        SDL_SetWindowPosition(g_window, SDL_WINDOWPOS_CENTERED_DISPLAY(display), SDL_WINDOWPOS_CENTERED_DISPLAY(display));
    } else {
        // borderless: the desktop's own mode; fullscreen with a size: the display's closest mode
        SDL_DisplayMode mode{};
        bool exclusive = s.display_mode == DisplayMode::Fullscreen && s.width && s.height &&
                         (s.width != g_desktop_w || s.height != g_desktop_h) &&
                         SDL_GetClosestFullscreenDisplayMode(display, int(s.width), int(s.height), 0.0f, true, &mode);
        SDL_SetWindowFullscreenMode(g_window, exclusive ? &mode : nullptr);
        SDL_SetWindowFullscreen(g_window, true);
    }
    SDL_SyncWindow(g_window);
    ReadPixels();
}

void DumpThreads() {
    gpu::g_capture = true;
    for (auto& t : kernel::Threads())
        if (t->ctx) {
            LOGI("thread %X", t->id);
            kernel::LogGuestStack(*t->ctx, 32);
        }
}

// a crash: the guest registers and return addresses go to the log, then the signal's own handling (a core dump where
// the system keeps them)
void OnCrash(int sig, siginfo_t* info, void*) {
    static std::atomic<bool> once{false};
    if (!once.exchange(true)) {
        kernel::Thread* t = kernel::Current();
        LOGE("signal %d (%s) at address %p%s", sig, strsignal(sig), info ? info->si_addr : nullptr,
             t ? "" : ", not on a guest thread");
        if (t && t->ctx) {
            uint64_t va = info ? uint64_t(reinterpret_cast<uintptr_t>(info->si_addr)) : 0;
            uint64_t g = uint64_t(reinterpret_cast<uintptr_t>(kernel::g_base));
            LOGE("  on guest thread %X, guest address %08llX", t->id, (unsigned long long)(va - g));
            kernel::LogGuestStack(*t->ctx, 256);
        }
        logx::Flush();
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

// SDL's key as the Windows key code GameInfo::message is given, 0 for one it does not get
uintptr_t WindowsKey(SDL_Scancode code) {
    if (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F12) return 0x70 + uintptr_t(code - SDL_SCANCODE_F1);
    return 0;
}

std::string Utf8Of(char32_t c) {
    std::string out;
    if (c < 0x80) {
        out += char(c);
    } else if (c < 0x800) {
        out += char(0xC0 | (c >> 6));
        out += char(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out += char(0xE0 | (c >> 12));
        out += char(0x80 | ((c >> 6) & 0x3F));
        out += char(0x80 | (c & 0x3F));
    } else {
        out += char(0xF0 | (c >> 18));
        out += char(0x80 | ((c >> 12) & 0x3F));
        out += char(0x80 | ((c >> 6) & 0x3F));
        out += char(0x80 | (c & 0x3F));
    }
    return out;
}

}  // namespace

std::string Utf8(std::wstring_view text) {
    std::string out;
    for (wchar_t c : text) out += Utf8Of(char32_t(c));
    return out;
}

std::wstring Wide(std::string_view text) {
    std::wstring out;
    for (size_t i = 0; i < text.size();) {
        uint8_t b = uint8_t(text[i]);
        int extra = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : b >= 0xC0 ? 1 : 0;
        char32_t c = extra == 3 ? b & 0x07 : extra == 2 ? b & 0x0F : extra == 1 ? b & 0x1F : b;
        for (int k = 1; k <= extra && i + k < text.size(); k++) c = (c << 6) | (uint8_t(text[i + k]) & 0x3F);
        out += wchar_t(c);
        i += size_t(extra) + 1;
    }
    return out;
}

std::filesystem::path ExeDir() {
    static const std::filesystem::path dir = [] {
        std::error_code ec;
        return std::filesystem::read_symlink("/proc/self/exe", ec).parent_path();
    }();
    return dir;
}

std::wstring Argument(const wchar_t* name) {
    std::string flag = "--" + Utf8(name);
    const std::vector<std::string>& args = Arguments();
    for (size_t i = 1; i < args.size(); i++) {
        std::string_view arg = args[i];
        if (arg == flag && i + 1 < args.size()) return Wide(args[i + 1]);
        if (arg.size() > flag.size() && arg.substr(0, flag.size()) == flag && arg[flag.size()] == '=')
            return Wide(arg.substr(flag.size() + 1));
    }
    return {};
}

namespace {

// --data, else RECOMPLAUNCHER_DATA; empty without either
std::filesystem::path PickedDataDir() {
    static const std::filesystem::path dir = [] {
        std::string picked = Utf8(Argument(L"data"));
        if (const char* env = picked.empty() ? std::getenv("RECOMPLAUNCHER_DATA") : nullptr) picked = env;
        if (picked.empty()) return std::filesystem::path();
        std::error_code ec;
        std::filesystem::path path = std::filesystem::absolute(picked, ec);
        std::filesystem::create_directories(path, ec);
        return path;
    }();
    return dir;
}

}  // namespace

bool DataMoved() { return !PickedDataDir().empty(); }
std::filesystem::path DataDir() { return DataMoved() ? PickedDataDir() : ExeDir(); }
std::filesystem::path CacheDir() { return DataMoved() ? DataDir() / "cache" : DataDir(); }

bool Preparing() {
    static const bool preparing = [] {
        const std::vector<std::string>& args = Arguments();
        return std::find(args.begin() + (args.empty() ? 0 : 1), args.end(), "--prepare") != args.end();
    }();
    return preparing;
}

void Say(const std::string& line) {
    LOGR("%s", line.c_str());
    std::string text = line + "\n";
    fwrite(text.data(), 1, text.size(), stdout);
    fflush(stdout);
}

int Instance() {
    static const int n = [] {
        const std::vector<std::string>& args = Arguments();
        for (size_t i = 1; i + 1 < args.size(); i++)
            if (args[i] == "--instance") return std::max(0, std::min(8, std::atoi(args[i + 1].c_str())));
        return 0;
    }();
    return n;
}

void* Window() { return g_window; }

std::recursive_mutex& UiLock() {
    static std::recursive_mutex m;
    return m;
}

void ApplyDisplay() {
    SDL_Event e{};
    e.type = g_apply_event;
    if (g_apply_event) SDL_PushEvent(&e);
}

void OpenGameWindow(bool apply) {
    if (apply) ApplyDisplay();
}

// no boot splash and no handover between images on Linux: the window is up from the start
bool OpenSplash() { return false; }
void SplashFirstFrame() {}
void CloseSplash() {}
bool StartHandover() { return false; }
bool HandingOver() { return false; }
void FinishHandover() {}

Mode Desktop() { return {g_desktop_w, g_desktop_h}; }

void WindowPixels(uint32_t& width, uint32_t& height) {
    width = g_pixels_w;
    height = g_pixels_h;
}

std::vector<Mode> DisplayModes() {
    std::lock_guard<std::mutex> lock(g_modes_lock);
    return g_modes;
}

std::vector<const char*> VulkanInstanceExtensions() {
    Uint32 count = 0;
    const char* const* names = SDL_Vulkan_GetInstanceExtensions(&count);
    return names ? std::vector<const char*>(names, names + count) : std::vector<const char*>();
}

bool VulkanSurface(void* instance, void* surface) {
    if (SDL_Vulkan_CreateSurface(g_window, static_cast<VkInstance>(instance), nullptr, static_cast<VkSurfaceKHR*>(surface)))
        return true;
    LOGE("vulkan: %s", SDL_GetError());
    return false;
}

void UiNewFrame() {
    static auto last = std::chrono::steady_clock::now();
    auto now = std::chrono::steady_clock::now();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(float(g_pixels_w.load()), float(g_pixels_h.load()));
    io.DeltaTime = std::max(std::chrono::duration<float>(now - last).count(), 1.0f / 1000.0f);
    last = now;
}

void Quit() {
    SDL_Event e{};
    e.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&e);
}

bool KeyDown(int scancode) {
    // XBE_KEYS_UNFOCUSED set: keys count without the keyboard focus, for scripted tests
    static const bool unfocused = std::getenv("XBE_KEYS_UNFOCUSED") != nullptr;
    if ((!g_focused && !unfocused) || !g_window) return false;
    int count = 0;
    const bool* keys = SDL_GetKeyboardState(&count);
    return keys && scancode > 0 && scancode < count && keys[scancode];
}

bool MessageBox(const std::wstring& title, const std::wstring& text, int kind) {
    std::string t = Utf8(title), m = Utf8(text);
    LOGR("%s: %s", t.c_str(), m.c_str());
    fprintf(stderr, "%s: %s\n", t.c_str(), m.c_str());
    if (kind != 2) {
        SDL_ShowSimpleMessageBox(kind == 1 ? SDL_MESSAGEBOX_WARNING : SDL_MESSAGEBOX_ERROR, t.c_str(), m.c_str(), nullptr);
        return true;
    }
    const SDL_MessageBoxButtonData buttons[] = {{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "No"},
                                                {0, 1, "Yes"}};
    SDL_MessageBoxData box{SDL_MESSAGEBOX_WARNING, nullptr, t.c_str(), m.c_str(), 2, buttons, nullptr};
    int picked = 0;
    return SDL_ShowMessageBox(&box, &picked) && picked == 1;  // no way to ask: no
}

void Pace() {
    using clock = std::chrono::steady_clock;
    static clock::time_point next = clock::now();
    uint32_t cap = Get().fps_cap;
    if (cap == kFpsCapRefresh) cap = g_refresh;
    auto now = clock::now();
    if (!cap) {
        next = now;
        return;
    }
    auto period = std::chrono::nanoseconds(1000000000ull / cap);
    next += period;
    if (next < now - period) next = now;
    while (clock::now() + std::chrono::milliseconds(2) < next) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    while (clock::now() < next) std::this_thread::yield();
}

void LogSystem() {
    std::time_t now = std::time(nullptr);
    char date[32] = {};
    std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
    LOGR("%s (%s), %s", Utf8(kGame.title).c_str(), IMAGE_XBE, date);
    LOGR("Path: %s", ExeDir().c_str());
    if (DataMoved()) LOGR("Data: %s", DataDir().c_str());
    std::string os = "Linux";
    std::ifstream release("/etc/os-release");
    for (std::string line; std::getline(release, line);)
        if (line.rfind("PRETTY_NAME=", 0) == 0) {
            os = line.substr(12);
            os.erase(std::remove(os.begin(), os.end(), '"'), os.end());
        }
    utsname kernel_name{};
    uname(&kernel_name);
    LOGR("OS: %s, kernel %s", os.c_str(), kernel_name.release);
    std::string cpu = "unknown";
    std::ifstream info("/proc/cpuinfo");
    for (std::string line; std::getline(info, line);)
        if (line.rfind("model name", 0) == 0 && line.find(':') != std::string::npos) {
            cpu = line.substr(line.find(':') + 2);
            break;
        }
    LOGR("CPU: %s (%ld threads)", cpu.c_str(), sysconf(_SC_NPROCESSORS_ONLN));
    struct sysinfo memory {};
    sysinfo(&memory);
    LOGR("RAM: %.1f GB", double(memory.totalram) * memory.mem_unit / 1073741824.0);
    LogSettings();
}

}  // namespace app

int MessageBoxW(const void*, const wchar_t* text, const wchar_t* title, unsigned flags) {
    int kind = (flags & MB_YESNO) ? 2 : (flags & 0xF0u) == MB_ICONWARNING ? 1 : 0;
    bool yes = app::MessageBox(title ? title : L"", text ? text : L"", kind);
    return kind == 2 ? (yes ? IDYES : IDNO) : IDOK;
}

int main(int, char**) {
    std::setlocale(LC_CTYPE, "");  // %ls in the log's lines
    struct sigaction crash {};
    crash.sa_sigaction = app::OnCrash;
    crash.sa_flags = SA_SIGINFO;
    for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) sigaction(sig, &crash, nullptr);
    signal(SIGPIPE, SIG_IGN);

    bool relaunched = false;
    for (const std::string& arg : app::Arguments()) relaunched |= arg == "--relaunched";
    std::string log = app::kGame.log;
    if (app::Instance() > 1) log += "-" + std::to_string(app::Instance());
    if (app::Preparing()) log += "-setup";
    logx::Init((app::DataDir() / "logs").string(), log, relaunched);
    app::Load();
    if (app::kGame.init) app::kGame.init();
    if (relaunched && !logx::kVerbose) LOGR("Relaunched: %s", IMAGE_XBE);
    else app::LogSystem();

    app::GameFiles game;
    if (!app::FindGame(game)) return 1;
    if (app::Preparing()) {
        int code = app::PrepareOnly(game);
        logx::Flush();
        return code;
    }
    if (!app::PrepareGameCode(game)) return 1;

    SDL_SetAppMetadata(app::Utf8(app::kGame.title).c_str(), nullptr, nullptr);
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        LOGE("SDL failed to start: %s", SDL_GetError());
        app::MessageBox(app::kGame.short_title, L"The window system could not be started, see the log in the logs folder.");
        return 1;
    }
    app::g_apply_event = SDL_RegisterEvents(1);
    std::string title = app::Utf8(app::kGame.title);
    if (app::Instance()) title += " [" + std::to_string(app::Instance()) + "]";
    app::g_window = SDL_CreateWindow(title.c_str(), 1280, 720, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!app::g_window) {
        LOGE("no window: %s", SDL_GetError());
        app::MessageBox(app::kGame.short_title, L"The game's window could not be opened. It needs a graphics driver with Vulkan.");
        return 1;
    }
    app::ApplyNow();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.BackendPlatformName = "xbe_sdl3";

    input::Init();
    if (app::kGame.window) app::kGame.window(app::g_window);
    std::string hdd = app::Instance() > 1 ? "hdd" + std::to_string(app::Instance()) : "hdd";
    if (!kernel::Boot(std::move(game.xbe), IMAGE_XBE, game.dir.string(), (app::DataDir() / hdd).string())) {
        app::MessageBox(app::kGame.short_title, L"The game failed to start, see the log in the logs folder.");
        return 1;
    }

    auto next_display_read = std::chrono::steady_clock::now();
    for (bool running = true; running;) {
        SDL_Event e;
        // a short wait: each turn also reads the controllers
        if (!SDL_WaitEventTimeout(&e, 2)) {
            if (auto now = std::chrono::steady_clock::now(); now >= next_display_read) {
                next_display_read = now + std::chrono::seconds(1);
                app::ReadDisplay();
            }
            continue;
        }
        if (e.type == app::g_apply_event) {
            app::ApplyNow();
            continue;
        }
        switch (e.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                running = false;
                break;
            case SDL_EVENT_KEY_DOWN: {
                uintptr_t key = app::WindowsKey(e.key.scancode);
                intptr_t result = 0;
                if (key && app::kGame.message)
                    app::kGame.message(app::g_window, WM_KEYDOWN, key, e.key.repeat ? intptr_t(1) << 30 : 0, &result);
                if (key == VK_F3 && !e.key.repeat) app::DumpThreads();
                break;
            }
            case SDL_EVENT_WINDOW_FOCUS_GAINED: app::g_focused = true; break;
            case SDL_EVENT_WINDOW_FOCUS_LOST: app::g_focused = false; break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            case SDL_EVENT_WINDOW_RESIZED:
            case SDL_EVENT_WINDOW_MINIMIZED:
            case SDL_EVENT_WINDOW_RESTORED:
            case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
                app::ReadPixels();
                app::ReadDisplay();
                break;
            case SDL_EVENT_GAMEPAD_ADDED: input::DeviceEvent(true, e.gdevice.which); break;
            case SDL_EVENT_GAMEPAD_REMOVED: input::DeviceEvent(false, e.gdevice.which); break;
            default: break;
        }
    }
    logx::Flush();
    kernel::Shutdown(0);
}
