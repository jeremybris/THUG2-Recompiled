// local patch, Linux: the recompiled game code is built on the player's PC, as app/game_code.cpp does it on Windows.
// xbe_recomp (in the compiler folder) translates each xbe of GameInfo::images to C++, and the system's clang compiles
// and links that into lib<exe>.so. The first start does this behind a small progress window; --prepare prints the
// progress instead. Finished objects are kept, so a build cut short carries on at the next start.
#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <string_view>
#include <thread>

#include <SDL3/SDL.h>
#include <toml++/toml.hpp>

#include "app/app.h"
#include "core/log.h"
#include "image_symbols.h"
#include "kernel/disc.h"
#include "xbe/xbe.h"

extern const char kImageSha1[];  // the xbe the build recompiled into this executable, written by CMake

namespace dispatch {
bool Load(const std::filesystem::path& dll);  // cpu/dispatch.cpp
}

namespace app {

namespace {

namespace fs = std::filesystem;

struct Image {
    std::string exe;
    std::string xbe;
    fs::path config;
};

// as cmake/XbeRecomp.cmake compiles it
const std::vector<std::string> kClangFlags = {"-std=c++20", "-O2", "-march=x86-64-v2", "-fno-strict-aliasing", "-DNDEBUG",
                                              "-DX86_GAME_CODE", "-nostdinc", "-nostdinc++", "-w", "-fPIC"};
constexpr uint64_t kJobMemory = 512ull << 20;  // a compiler's peak on the biggest file is about half of this
constexpr uint64_t kDiskNeeded = 1ull << 30;

enum class Stage { Translating, Compiling, Linking, Ready };

struct Progress {
    std::atomic<Stage> stage{Stage::Translating};
    std::atomic<uint64_t> bytes_done{0};
    std::atomic<uint64_t> bytes_total{0};
    std::atomic<uint32_t> files_done{0};
    std::atomic<uint32_t> files_total{0};
    std::atomic<uint32_t> first_wave{1};
    std::atomic<int64_t> compile_start{0};
    std::atomic<bool> cancel{false};
};

Progress g_progress;
std::string g_failure;

int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

fs::path CompilerDir() { return ExeDir() / "compiler"; }

// a program on PATH, empty without it
fs::path OnPath(const std::string& name) {
    const char* path = std::getenv("PATH");
    std::string_view dirs = path ? path : "/usr/local/bin:/usr/bin:/bin";
    while (!dirs.empty()) {
        size_t end = dirs.find(':');
        fs::path candidate = fs::path(dirs.substr(0, end)) / name;
        if (access(candidate.c_str(), X_OK) == 0) return candidate;
        dirs = end == std::string_view::npos ? std::string_view() : dirs.substr(end + 1);
    }
    return {};
}

// clang++: one in the compiler folder, else the system's, the unversioned name before the newest versioned one
fs::path Clang() {
    static const fs::path clang = [] {
        if (fs::path bundled = CompilerDir() / "clang++"; access(bundled.c_str(), X_OK) == 0) return bundled;
        if (fs::path found = OnPath("clang++"); !found.empty()) return found;
        for (int version = 30; version >= 14; version--)
            if (fs::path found = OnPath("clang++-" + std::to_string(version)); !found.empty()) return found;
        return fs::path();
    }();
    return clang;
}

// the linker flag: lld beside that clang or on PATH, else the system's linker
bool HaveLld() {
    static const bool have = [] {
        fs::path beside = Clang().parent_path() / "ld.lld";
        return access(beside.c_str(), X_OK) == 0 || !OnPath("ld.lld").empty();
    }();
    return have;
}

uint32_t EntryOf(const std::vector<uint8_t>& xbe) {
    xbe::Image image;
    std::string error;
    return image.Parse(xbe, error) ? image.entry : 0;
}

fs::path ConfigFor(const std::string& xbe, const std::vector<uint8_t>& data = {}) {
    uint32_t entry = data.empty() ? 0 : EntryOf(data);
    fs::path first;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(CompilerDir() / "config", ec)) {
        try {
            toml::table t = toml::parse_file(e.path().string());
            if (fs::path(t["xbe"]["path"].value_or(std::string())).filename() != xbe) continue;
            if (entry && t["xbe"]["entry"].value_or(int64_t(0)) == entry) return e.path();
            if (first.empty()) first = e.path();
        } catch (const toml::parse_error&) {
        }
    }
    return first;
}

std::vector<Image> Images() {
    std::vector<Image> images;
    for (auto& [xbe, exe] : kGame.images) images.push_back({exe, xbe, ConfigFor(xbe)});
    return images;
}

fs::path BuildDir() { return DataMoved() ? DataDir() / "build" : ExeDir(); }
fs::path WorkDir(const Image& image) { return (DataMoved() ? BuildDir() : CompilerDir()) / "work" / image.exe; }
fs::path CodeLibrary(const Image& image) { return BuildDir() / ("lib" + image.exe + ".so"); }
fs::path StampFile(const Image& image) { return BuildDir() / (image.exe + "_built.txt"); }
fs::path CompileLog() { return DataDir() / "logs" / "compile.log"; }

bool RecordFailure(const std::string& what) {
    g_failure = what;
    LOGE("Game code: %s", what.c_str());
    return false;
}

struct Target {
    const Image* image = nullptr;
    std::vector<uint8_t> xbe;
    std::string stamp;
};

// a library serves the executable it was built for and the xbe it was translated from
bool StampFor(const Image& image, const std::vector<uint8_t>& xbe, std::string& stamp) {
    struct stat exe {};
    if (stat((ExeDir() / image.exe).c_str(), &exe) != 0) return false;
    uint64_t time = uint64_t(exe.st_mtim.tv_sec) * 1000000000ull + uint64_t(exe.st_mtim.tv_nsec);
    stamp = std::to_string(exe.st_size) + " " + std::to_string(time) + " " + Sha1(xbe);
    return true;
}

// the developer build's library has no stamp: it is current when newer than the executable and the game is the
// release it was built from
bool Current(const Target& target) {
    std::error_code ec;
    fs::file_time_type built = fs::last_write_time(CodeLibrary(*target.image), ec);
    if (ec) return false;
    std::ifstream f(StampFile(*target.image));
    bool built_release = target.image->xbe != IMAGE_XBE || Sha1(target.xbe) == kImageSha1;
    if (!f) return built_release && built > fs::last_write_time(ExeDir() / target.image->exe, ec);
    std::string line;
    return std::getline(f, line) && line == target.stamp;
}

bool ReadXbe(const GameFiles& game, const char* name, std::vector<uint8_t>& out) {
    if (std::string_view(name) == IMAGE_XBE) {
        out = game.xbe;
        return true;
    }
    std::ifstream f(game.dir / name, std::ios::binary);
    if (f) {
        out.assign(std::istreambuf_iterator<char>(f), {});
        return true;
    }
    const kernel::Disc* disc = kernel::MountedDisc();
    return disc && disc->Load(name, out);
}

std::vector<Target> StaleTargets(const GameFiles& game, std::vector<Image>& images) {
    std::vector<Target> stale;
    for (Image& image : images) {
        Target target{&image};
        if (!ReadXbe(game, image.xbe.c_str(), target.xbe)) {
            LOGR("Game code: no %s in the game files, %s is not built", image.xbe.c_str(), image.exe.c_str());
            continue;
        }
        image.config = ConfigFor(image.xbe, target.xbe);
        if (!StampFor(image, target.xbe, target.stamp) || Current(target)) continue;
        stale.push_back(std::move(target));
    }
    return stale;
}

struct Job {
    fs::path source;
    fs::path object;
    uint64_t bytes = 0;
};

uint32_t PartitionCount(const Image& image) {
    try {
        toml::table t = toml::parse_file(image.config.string());
        return uint32_t(t["xbe"]["partitions"].value_or(int64_t(0)));
    } catch (const toml::parse_error&) {
        return 0;
    }
}

fs::file_time_type SharedInputsTime(const Image& image) {
    std::error_code ec;
    fs::file_time_type newest = fs::last_write_time(WorkDir(image) / "x86_recomp_shared.h", ec);
    newest = std::max(newest, fs::last_write_time(Clang(), ec));
    for (auto& e : fs::recursive_directory_iterator(CompilerDir() / "include", ec))
        newest = std::max(newest, e.last_write_time(ec));
    return newest;
}

void AddJobs(const Image& image, std::vector<Job>& jobs) {
    fs::path work = WorkDir(image);
    std::vector<std::string> names{"x86_func_mapping"};
    for (uint32_t i = 0; i < PartitionCount(image); i++) names.push_back("x86_recomp." + std::to_string(i));
    fs::file_time_type shared = SharedInputsTime(image);
    for (const std::string& name : names) {
        Job job{work / (name + ".cpp"), work / (name + ".o")};
        std::error_code ec;
        job.bytes = fs::file_size(job.source, ec);
        fs::file_time_type built = fs::last_write_time(job.object, ec);
        if (!ec && built > shared && built > fs::last_write_time(job.source, ec)) continue;
        jobs.push_back(std::move(job));
    }
}

// compilers that run at once: one a processor, as many as the free memory holds
size_t Slots() {
    uint64_t available = 0;
    std::ifstream info("/proc/meminfo");
    for (std::string key; info >> key;) {
        uint64_t kb = 0;
        info >> kb;
        if (key == "MemAvailable:") available = kb << 10;
        info.ignore(256, '\n');
    }
    size_t by_memory = size_t(available / kJobMemory);
    size_t by_cpu = size_t(std::max(sysconf(_SC_NPROCESSORS_ONLN), 1L));
    return std::clamp<size_t>(std::min(by_memory, by_cpu), 1, 64);
}

// starts and waits on the build's processes; each ends with this process
class Processes {
public:
    Processes() {
        std::error_code ec;
        fs::create_directories(CompileLog().parent_path(), ec);
        log_ = open(CompileLog().c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0644);
    }
    ~Processes() {
        Cancel();
        if (log_ >= 0) close(log_);
    }

    // 0 when it did not start; its output goes to logs/compile.log
    pid_t Start(const std::vector<std::string>& command, const fs::path& dir) {
        std::vector<char*> argv;
        for (const std::string& arg : command) argv.push_back(const_cast<char*>(arg.c_str()));
        argv.push_back(nullptr);
        pid_t parent = getpid();
        pid_t pid = fork();
        if (pid < 0) return 0;
        if (pid == 0) {
            prctl(PR_SET_PDEATHSIG, SIGKILL);
            if (getppid() != parent) _exit(127);
            if (log_ >= 0) {
                dup2(log_, STDOUT_FILENO);
                dup2(log_, STDERR_FILENO);
            }
            if (chdir(dir.c_str()) != 0) _exit(127);
            nice(5);
            execv(argv[0], argv.data());
            _exit(127);
        }
        running_.push_back(pid);
        return pid;
    }

    // waits for one of the running processes, up to 250 ms: its pid and exit code, 0 when none ended yet
    pid_t WaitAny(int& code) {
        for (int tries = 0; tries < 25; tries++) {
            for (size_t i = 0; i < running_.size(); i++) {
                int status = 0;
                if (waitpid(running_[i], &status, WNOHANG) != running_[i]) continue;
                pid_t pid = running_[i];
                running_.erase(running_.begin() + ptrdiff_t(i));
                code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
                return pid;
            }
            usleep(10000);
        }
        return 0;
    }

    // every process to its end; false when cancelled or one failed
    bool WaitAll(std::vector<int>* codes = nullptr) {
        bool ok = true;
        while (!running_.empty()) {
            if (g_progress.cancel) return Cancel();
            int code = 0;
            if (!WaitAny(code)) continue;
            if (codes) codes->push_back(code);
            ok = ok && code == 0;
        }
        return ok;
    }

    bool Cancel() {
        for (pid_t pid : running_) {
            kill(pid, SIGKILL);
            waitpid(pid, nullptr, 0);
        }
        running_.clear();
        return false;
    }

private:
    int log_ = -1;
    std::vector<pid_t> running_;
};

// xbe_recomp writes each image's C++ into its work folder
bool Translate(std::vector<Target>& targets, Processes& run) {
    for (Target& target : targets) {
        fs::path work = WorkDir(*target.image);
        fs::path xbe = work / target.image->xbe;
        std::ofstream(xbe, std::ios::binary).write(reinterpret_cast<const char*>(target.xbe.data()), std::streamsize(target.xbe.size()));
        std::vector<std::string> command = {(CompilerDir() / "xbe_recomp").string(), target.image->config.string(), xbe.string(),
                                            work.string(), "--xdk", (CompilerDir() / "xdk").string()};
        if (!run.Start(command, work)) return RecordFailure("xbe_recomp could not be started.");
    }
    if (run.WaitAll()) return true;
    return g_progress.cancel ? false : RecordFailure("Translating the game's code failed.");
}

std::vector<std::string> CompileCommand(const Job& job) {
    fs::path include = CompilerDir() / "include";
    std::vector<std::string> command = {Clang().string()};
    command.insert(command.end(), kClangFlags.begin(), kClangFlags.end());
    for (std::string arg : {std::string("-isystem"), (include / "freestanding").string(), "-I" + include.string(), std::string("-c"),
                            job.source.filename().string(), std::string("-o"), job.object.filename().string() + ".tmp"})
        command.push_back(std::move(arg));
    return command;
}

// an object is written beside its final name and moved there once whole
bool FinishJob(const Job& job, int code) {
    std::string name = job.source.parent_path().filename().string() + "/" + job.source.filename().string();
    if (code != 0) return RecordFailure("Compiling " + name + " failed.");
    fs::path temp = job.object;
    temp += ".tmp";
    std::error_code ec;
    fs::rename(temp, job.object, ec);
    if (ec) return RecordFailure("Saving the compiled " + name + " failed.");
    g_progress.bytes_done += job.bytes;
    g_progress.files_done++;
    return true;
}

// the biggest files first, as many at once as Slots allows
bool Compile(std::vector<Job>& jobs, Processes& run) {
    std::sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& b) { return a.bytes > b.bytes; });
    size_t slots = Slots();
    LOGR("Game code: compiling %zu files, %zu at a time, with %s", jobs.size(), slots, Clang().c_str());
    for (const Job& job : jobs) g_progress.bytes_total += job.bytes;
    g_progress.files_total = uint32_t(jobs.size());
    g_progress.first_wave = uint32_t(std::min(slots, jobs.size()));
    g_progress.compile_start = NowMs();
    g_progress.stage = Stage::Compiling;

    std::vector<std::pair<pid_t, const Job*>> running;
    size_t next = 0;
    while (next < jobs.size() || !running.empty()) {
        for (; running.size() < slots && next < jobs.size(); next++) {
            pid_t pid = run.Start(CompileCommand(jobs[next]), jobs[next].source.parent_path());
            if (!pid) {
                RecordFailure("clang could not be started.");
                return run.Cancel();
            }
            running.push_back({pid, &jobs[next]});
        }
        int code = 0;
        pid_t done = run.WaitAny(code);
        if (g_progress.cancel) return run.Cancel();
        if (!done) continue;
        auto it = std::find_if(running.begin(), running.end(), [&](auto& r) { return r.first == done; });
        if (it == running.end()) continue;
        if (!FinishJob(*it->second, code)) return run.Cancel();
        running.erase(it);
    }
    return true;
}

// the objects into the library; what it calls of the runtime and the C library is found in the executable when it is
// opened. Then the stamp says what it was built from.
bool Link(const Target& target, Processes& run) {
    const Image& image = *target.image;
    fs::path work = WorkDir(image);
    fs::path temp = CodeLibrary(image);
    temp += ".tmp";
    std::vector<std::string> command = {Clang().string(), "-shared", "-nostdlib", "-Wl,--allow-shlib-undefined", "-o", temp.string(),
                                        "x86_func_mapping.o"};
    if (HaveLld()) command.insert(command.begin() + 1, "-fuse-ld=lld");
    for (uint32_t i = 0; i < PartitionCount(image); i++) command.push_back("x86_recomp." + std::to_string(i) + ".o");
    if (!run.Start(command, work)) return RecordFailure("The linker could not be started.");
    std::string name = CodeLibrary(image).filename().string();
    if (!run.WaitAll()) return g_progress.cancel ? false : RecordFailure("Linking " + name + " failed.");
    std::error_code ec;
    fs::rename(temp, CodeLibrary(image), ec);
    if (ec) return RecordFailure("Saving " + name + " failed.");
    std::ofstream(StampFile(image)) << target.stamp << "\n";
    return true;
}

bool Build(std::vector<Target>& targets) {
    // the stamp goes before anything is written, so a build cut short never looks finished
    for (const Target& target : targets) {
        std::error_code ec;
        fs::remove(StampFile(*target.image), ec);
    }
    Processes run;
    if (!Translate(targets, run)) return false;
    std::vector<Job> jobs;
    for (const Target& target : targets) AddJobs(*target.image, jobs);
    if (!Compile(jobs, run)) return false;
    g_progress.stage = Stage::Linking;
    for (const Target& target : targets)
        if (!Link(target, run)) return false;
    return true;
}

// what stops a build before it starts, for the player to fix; empty when nothing does
std::string Blocker(const std::vector<Target>& targets) {
    const char* missing = "The compiler folder is missing files. Extract the whole release again, then start the game.";
    if (access((CompilerDir() / "xbe_recomp").c_str(), X_OK) != 0) return missing;
    if (Clang().empty())
        return "The game's code is compiled on this PC the first time, which needs clang. Install it (on Ubuntu or Debian: "
               "sudo apt install clang lld; on Fedora: sudo dnf install clang lld; on Arch: sudo pacman -S clang lld), then "
               "start the game again.";
    for (const Target& target : targets) {
        if (target.image->config.empty()) return missing;
        std::error_code ec;
        fs::create_directories(WorkDir(*target.image), ec);
        if (ec) return "The game's folder cannot be written to. Move it somewhere you can write to, such as your home folder.";
    }
    struct statvfs disk {};
    if (statvfs(BuildDir().c_str(), &disk) == 0 && uint64_t(disk.f_bavail) * disk.f_frsize < kDiskNeeded)
        return "Preparing the game needs 1 GB of free space on the drive it is on.";
    return {};
}

std::string StageText() {
    switch (g_progress.stage.load()) {
        case Stage::Translating: return "Translating the game's code";
        case Stage::Compiling:
            return "Compiling the game's code, file " + std::to_string(std::min(g_progress.files_done + 1, g_progress.files_total.load())) +
                   " of " + std::to_string(g_progress.files_total);
        case Stage::Linking: return "Linking the game's code";
        default: return "The game is ready";
    }
}

std::string TimeLeftText() {
    if (g_progress.stage != Stage::Compiling) return {};
    uint64_t done = g_progress.bytes_done;
    if (g_progress.files_done < g_progress.first_wave || !done) return "Working out the time left";
    double elapsed = double(NowMs() - g_progress.compile_start);
    double left = elapsed * double(g_progress.bytes_total - done) / double(done);
    int minutes = int(left / 60000.0 + 0.5);
    if (minutes < 1) return "Less than a minute left";
    return "About " + std::to_string(minutes) + (minutes == 1 ? " minute left" : " minutes left");
}

float Fraction() {
    switch (g_progress.stage.load()) {
        case Stage::Translating: return 0.01f;
        case Stage::Compiling:
            return 0.02f + 0.96f * (g_progress.bytes_total ? float(g_progress.bytes_done) / float(g_progress.bytes_total) : 0.0f);
        case Stage::Linking: return 0.99f;
        default: return 1.0f;
    }
}

std::string CompileLogTail() {
    constexpr size_t kTailBytes = 1500;
    std::ifstream f(CompileLog(), std::ios::binary | std::ios::ate);
    if (!f) return {};
    std::streamoff size = f.tellg();
    std::streamoff start = size > std::streamoff(kTailBytes) ? size - std::streamoff(kTailBytes) : 0;
    std::string tail(size_t(size - start), '\0');
    f.seekg(start);
    f.read(tail.data(), std::streamsize(tail.size()));
    if (start) tail.erase(0, tail.find('\n') + 1);  // from a whole line
    return tail;
}

std::string ProgressLine() {
    std::string text = StageText();
    if (std::string left = TimeLeftText(); !left.empty()) text += ". " + left;
    char number[16];
    snprintf(number, sizeof(number), "%.3f", Fraction());
    return std::string("progress ") + number + " " + text;
}

// the build on its own thread, its progress printed from this one; a line at least once a minute
bool BuildPrinting(std::vector<Target>& targets) {
    std::atomic<bool> finished{false};
    bool ok = false;
    std::thread worker([&] {
        ok = Build(targets);
        finished = true;
    });
    std::string last;
    int64_t last_time = 0;
    while (!finished) {
        std::string line = ProgressLine();
        if (line != last || NowMs() - last_time > 60000) {
            Say(line);
            last = line;
            last_time = NowMs();
        }
        usleep(250000);
    }
    worker.join();
    if (ok) {
        Say("progress 1 The game is ready");
        return true;
    }
    if (std::string tail = CompileLogTail(); !tail.empty()) Say(tail);
    Say("The full details are in " + CompileLog().string());
    Say("Preparing the game failed. " + g_failure);  // the reason last: a launcher shows the last lines
    return false;
}

// the build on its own thread behind a small window: the stage and time left in its title, a bar below. Closing the
// window stops the build. Without a display the progress is printed instead.
bool BuildWithWindow(std::vector<Target>& targets) {
    if (std::string blocker = Blocker(targets); !blocker.empty()) {
        MessageBox(kGame.title, Wide(blocker));
        return false;
    }
    SDL_Window* window = SDL_Init(SDL_INIT_VIDEO) ? SDL_CreateWindow("Preparing the game", 640, 96, 0) : nullptr;
    if (!window) return BuildPrinting(targets);
    SDL_DisableScreenSaver();
    std::atomic<bool> finished{false};
    bool ok = false;
    std::thread worker([&] {
        ok = Build(targets);
        finished = true;
    });
    std::string last;
    while (!finished) {
        for (SDL_Event e; SDL_PollEvent(&e);)
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) g_progress.cancel = true;
        std::string text = "Preparing the game: " + StageText();
        if (std::string left = TimeLeftText(); !left.empty()) text += ". " + left;
        if (text != last) SDL_SetWindowTitle(window, text.c_str());
        last = text;
        if (SDL_Surface* surface = SDL_GetWindowSurface(window)) {
            const SDL_PixelFormatDetails* format = SDL_GetPixelFormatDetails(surface->format);
            SDL_FillSurfaceRect(surface, nullptr, SDL_MapRGB(format, nullptr, 10, 11, 10));
            SDL_Rect bar{32, 36, surface->w - 64, 24};
            SDL_FillSurfaceRect(surface, &bar, SDL_MapRGB(format, nullptr, 28, 33, 26));
            bar.w = int(float(bar.w) * Fraction());
            SDL_FillSurfaceRect(surface, &bar, SDL_MapRGB(format, nullptr, 145, 158, 130));
            SDL_UpdateWindowSurface(window);
        }
        SDL_Delay(50);
    }
    worker.join();
    SDL_EnableScreenSaver();
    SDL_DestroyWindow(window);
    if (!ok && !g_progress.cancel) {
        std::string text = "Preparing the game failed. " + g_failure;
        if (std::string tail = CompileLogTail(); !tail.empty()) text += "\n\nThe last lines of the log:\n\n" + tail;
        text += "\n\nThe full details are in " + CompileLog().string();
        MessageBox(kGame.title, Wide(text));
    }
    return ok;
}

// one build at a time: a second copy of the game started meanwhile waits for it, then finds the library current
class BuildLock {
public:
    BuildLock() {
        std::error_code ec;
        fs::create_directories(BuildDir(), ec);
        file_ = open((BuildDir() / ".game_code.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (file_ >= 0) flock(file_, LOCK_EX);
    }
    ~BuildLock() {
        if (file_ >= 0) close(file_);
    }

private:
    int file_ = -1;
};

}  // namespace

int PrepareOnly(const GameFiles& game) {
    BuildLock lock;
    std::vector<Image> images = Images();
    std::vector<Target> stale = StaleTargets(game, images);
    if (stale.empty()) {
        Say("progress 1 Already built");
        return 0;
    }
    if (std::string blocker = Blocker(stale); !blocker.empty()) {
        Say(blocker);
        return 1;
    }
    for (const Target& target : stale) LOGR("Game code: building lib%s.so", target.image->exe.c_str());
    return BuildPrinting(stale) ? 0 : 1;
}

bool PrepareGameCode(const GameFiles& game) {
    std::vector<Image> images = Images();
    {
        BuildLock lock;
        std::vector<Target> stale = StaleTargets(game, images);
        for (const Target& target : stale) LOGR("Game code: building lib%s.so", target.image->exe.c_str());
        if (!stale.empty() && !BuildWithWindow(stale)) return false;
    }
    for (const Image& image : images)
        if (image.xbe == IMAGE_XBE && dispatch::Load(CodeLibrary(image))) return true;
    MessageBox(kGame.title, L"The game's code could not be loaded, see the log in the logs folder.");
    return false;
}

}  // namespace app
