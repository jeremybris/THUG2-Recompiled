#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace input {
struct Pad;
}

// the host side: window, settings
namespace app {

enum class DisplayMode : uint32_t { Fullscreen, Borderless, Windowed };
inline constexpr uint32_t kFpsCapRefresh = 1;  // fps_cap: the monitor's refresh rate
// local patch, set by the renderer: Windows HDR is on for the window's display; the swap chain is HDR10
inline std::atomic<bool> hdr_display{false};
inline std::atomic<bool> hdr_active{false};

// what draws the frame
enum class Renderer : uint32_t { D3D11, D3D12, Vulkan };
inline const char* RendererName(Renderer r) {
    if (r == Renderer::D3D11) return "Direct3D 11";
    return r == Renderer::Vulkan ? "Vulkan" : "Direct3D 12";
}
Renderer DefaultRenderer();  // Vulkan on Wine and Proton, Direct3D 12 where it runs, else Direct3D 11

struct Settings {
    DisplayMode display_mode = DisplayMode::Borderless;
    uint32_t width = 0, height = 0;  // 0 is the desktop mode
    uint32_t render_percent = 100;   // of the output height
    uint32_t aspect = 0;             // local patch: 0 by the output's shape, 1 always 4:3, 2 always 16:9
    bool hdr = false;                // local patch: HDR10 output where Windows HDR is on (Direct3D 12 renderer)
    uint32_t hdr_paper = 200;        // local patch: nits of SDR white
    uint32_t hdr_peak = 1000;        // local patch: nits the brightest highlights reach
    uint32_t fps_cap = 60;           // 0 unlimited, kFpsCapRefresh the monitor's refresh rate
    bool vsync = true;
    uint32_t aniso = 0;              // 0 as the game asks
    Renderer renderer = DefaultRenderer();  // one that fails to start, or loses the GPU, gives way to the others
    bool custom_textures = true;     // images in textures\replacement\ beside the exe replace the game's
    bool dump_textures = false;      // each texture once into textures\dumps\ beside the exe
    uint32_t texture_dump_format = 0;  // 0 PNG, 1 DDS
    uint32_t audio_output = 0;         // audio::kOutputAuto, Stereo, Surround or Mono
    std::string join_ip;                   // co-op: a host past the LAN the system link search also asks
    // local patch: the console's language setting, a code of Languages(). A settings file without it (a first start)
    // takes the computer's language.
    std::string language = "en";
};

// local patch: the languages offered for the console's language setting. A game reads that setting at its start and
// plays in the language if it has it, else in its own default.
struct Language {
    const char* code;  // ISO 639-1, the settings file's value
    const char* name;
    uint32_t console;  // the console's number for it (XC_LANGUAGE); 0: the console has none, it reports English
};
const std::vector<Language>& Languages();
const Language& LanguageOf(const std::string& code);  // English for a code not in the list
std::string SystemLanguage();  // the code of the language this computer is set to, "en" when it is not in the list
uint32_t ConsoleLanguage();    // XC_LANGUAGE as this run reports it: the setting as it was when the game first asked

Settings& Get();
void Load();
void Save();
void LogSettings();  // every setting, as the settings file has them
void LogSystem();    // the machine and the settings, at a run's start
void ApplyDisplay();  // any thread
struct Mode {
    uint32_t width, height;
};
Mode Desktop();
Mode Output();
float RenderScale(uint32_t guest_height);
// the output is 3:2 or wider: the console reports a widescreen TV and the frame is shown 16:9, else 4:3 as on a 4:3 TV
bool Widescreen();

std::filesystem::path ExeDir();
// local patch: where the game writes its files (settings, saves, logs, crash dumps, textures, the game code built on
// this PC): the folder given with --data <folder>, else RECOMPLAUNCHER_DATA (set by RecompLauncher), else beside the
// exe as before
std::filesystem::path DataDir();
bool DataMoved();                  // DataDir is a folder of its own
std::filesystem::path CacheDir();  // DataDir()/cache once moved (launchers leave it out of save backups), else DataDir()
// local patch: the value of --name=value or --name value on the command line, empty without it
std::wstring Argument(const wchar_t* name);
// local patch: --prepare builds the game code without a window, for a launcher's setup step, and exits
bool Preparing();
void Say(const std::string& line);  // a UTF-8 line on stdout and in the log
// the game in assets (game_files.cpp): its folder and this executable's xbe, from the extracted files or a disc
// image (.iso), which it mounts as D:; false after telling the player what is missing
struct GameFiles {
    std::filesystem::path dir;
    std::vector<uint8_t> xbe;
};
bool FindGame(GameFiles& game);
std::string Sha1(const std::vector<uint8_t>& data);  // lower case hex
// the recompiled code, <exe>.dll, built from the game in assets when missing or out of date (game_code.cpp) and
// loaded; false after telling the player why the game cannot start, or when they chose not to start it yet
bool PrepareGameCode(const GameFiles& game);
// local patch, --prepare: the same build with "progress <0 to 1> <text>" lines on stdout instead of the window; a
// failure's reason is the last line. Returns the exit code, 0 once the code is built and current.
int PrepareOnly(const GameFiles& game);
int Instance();  // --instance N on the command line, 0 without: a second copy on this PC for system link tests
void* Window();  // HWND
// boot splash: GameInfo::splash .bmp or .png beside the exe, up before the game window
bool OpenSplash();        // window thread, at launch; false without one, and the game window opens at once
void SplashFirstFrame();  // the game's first Swap: waits out the splash's minimum, then opens the game window
void CloseSplash();       // window thread
void OpenGameWindow(bool apply = true);  // any thread but the window thread's; returns once the window is up
// relaunched: the previous instance keeps its window up until this one has shown its first frames (handover.cpp)
bool StartHandover();   // window thread, at launch; true: the game window starts hidden
bool HandingOver();
void FinishHandover();  // any thread but the window thread's: opens the game window, lets the old instance go

// held around ImGui: the window thread's messages and the renderer's frame
std::recursive_mutex& UiLock();

// what the game repo defines once
struct Option {  // a setting in the settings file, flag or value
    const char* key;
    bool* flag;
    uint32_t* value;
};
struct GameInfo {
    const wchar_t* title;        // window and splash
    const wchar_t* short_title;  // message boxes
    const wchar_t* name;         // window classes, crash dumps, handover event
    const char* log;             // log prefix
    const char* settings;        // settings file beside the exe
    const wchar_t* splash;       // .bmp or .png beside the exe
    const wchar_t* missing;      // message when neither the game files nor a disc image are found
    std::vector<std::pair<const char*, const char*>> images;  // xbe file name, executable name
    std::vector<Option> options;
    // the settings file's toml::table, for what options cannot hold
    void (*load)(const void* table);
    void (*save)(void* table);
    void (*init)();                // after the settings load, before the window and boot
    void (*loaded)();              // image in memory, before its entry runs
    void (*window)(void* hwnd);    // the game window is up, before boot
    // window thread, each message after ImGui's; true returns result instead of the host's handling
    bool (*message)(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result);
    void (*ui)(double fps);        // each frame inside the ImGui frame, UiLock held
    void (*pad)(int port, input::Pad& pad);  // a polled pad before the game gets it
    void (*rumble)(int port, uint16_t& left, uint16_t& right);
    // xbe file name, SHA-1: other releases the executable runs, each from its own [xbe] named config
    std::vector<std::pair<const char*, const char*>> releases;
};
extern const GameInfo kGame;

// sleeps out the rest of the frame for the fps cap
void Pace();

#ifndef _WIN32
// local patch, Linux (runtime/linux/main.cpp): the window is SDL's, Window() its SDL_Window*
void WindowPixels(uint32_t& width, uint32_t& height);        // the window's drawable size
std::vector<const char*> VulkanInstanceExtensions();         // what a surface for the window needs
bool VulkanSurface(void* instance, void* surface);           // VkInstance, VkSurfaceKHR*
void UiNewFrame();                                           // ImGui's platform frame, UiLock held
void Quit();                                                 // closes the game as the window's close button does
// kind 0 an error, 1 a warning, 2 a yes or no question (true: yes)
bool MessageBox(const std::wstring& title, const std::wstring& text, int kind = 0);
std::string Utf8(std::wstring_view text);
std::wstring Wide(std::string_view text);
bool KeyDown(int scancode);                                  // SDL_Scancode, while the game window has the keyboard
std::vector<Mode> DisplayModes();                            // the window's display's modes, each size once
#endif

}  // namespace app
