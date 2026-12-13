// local patch, Linux: mixer output through SDL, as audio/xaudio2.cpp does it on Windows. The mix is 5.1; it plays as
// 5.1 on a device with those speakers (or when the audio output setting says so) and is folded to stereo otherwise.
#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#include <vector>

#include <SDL3/SDL.h>

#include "audio/audio.h"
#include "core/log.h"

namespace audio {

namespace {

// the console's stereo downmix in the DOLBY image: centre and back pair at -3 dB, no sub
constexpr float kCentreFold = 0.707f;
constexpr float kBackFold = 0.707f;
constexpr uint32_t kFrames = kRate / 100;  // 10 ms
constexpr uint32_t kQueuedBlocks = 4;      // what is kept ahead of the device
constexpr uint32_t kRetryBlocks = 100;     // a second between tries to open a device

std::atomic<bool> g_surround{false};
std::atomic<bool> g_mono{false};
std::atomic<uint32_t> g_mode{kOutputAuto};
std::atomic<bool> g_mode_changed{false};

// the default device's stream for the mode, null without a device
SDL_AudioStream* Open() {
    SDL_AudioSpec device{};
    bool known = SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &device, nullptr);
    uint32_t mode = g_mode;
    g_surround = mode == kOutputSurround || (mode == kOutputAuto && known && device.channels >= 6);
    g_mono = mode == kOutputMono;
    SDL_AudioSpec spec{SDL_AUDIO_F32, g_surround ? int(kChannels) : 2, int(kRate)};
    SDL_AudioStream* stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    static bool failed = false;  // said once while there is no device, not at every try
    if (!stream) {
        if (!failed) LOGE("audio: no output device, no sound: %s", SDL_GetError());
        failed = true;
        return nullptr;
    }
    failed = false;
    SDL_ResumeAudioStreamDevice(stream);
    LOGR("audio: %s output, %d device channels", g_mono ? "mono" : g_surround ? "5.1" : "stereo", known ? device.channels : 0);
    return stream;
}

// L = FL + kCentreFold C + kBackFold BL and R = FR + kCentreFold C + kBackFold BR without the sub; mono hears the
// average of the two, as the console's mono downmix
void Fold(const float* in, float* out, uint32_t frames, bool mono) {
    for (uint32_t i = 0; i < frames; i++, in += kChannels, out += 2) {
        float left = in[0] + kCentreFold * in[2] + kBackFold * in[4];
        float right = in[1] + kCentreFold * in[2] + kBackFold * in[5];
        if (mono) left = right = (left + right) * 0.5f;
        out[0] = left;
        out[1] = right;
    }
}

// with no device the mix still runs at its rate, so the title's sounds play out and end
void RenderUnheard(const std::function<void(float*, uint32_t)>& render) {
    std::vector<float> buf(kFrames * kChannels);
    auto start = std::chrono::steady_clock::now();
    for (uint32_t done = 0; done < kRetryBlocks;) {
        auto due = std::chrono::steady_clock::now() - start;
        for (; done < kRetryBlocks && done * std::chrono::milliseconds(10) < due; done++) render(buf.data(), kFrames);
        SDL_Delay(2);
    }
}

// until the mode changes or the device goes
void Pump(SDL_AudioStream* stream, const std::function<void(float*, uint32_t)>& render) {
    std::vector<float> mix(kFrames * kChannels), stereo(kFrames * 2);
    bool surround = g_surround, mono = g_mono;
    int block = int(kFrames * (surround ? kChannels : 2) * sizeof(float));
    for (;;) {
        if (g_mode_changed.exchange(false)) return;
        int queued = SDL_GetAudioStreamQueued(stream);
        if (queued < 0) return;
        if (queued >= block * int(kQueuedBlocks)) {
            SDL_Delay(2);
            continue;
        }
        render(mix.data(), kFrames);
        bool ok;
        if (surround) {
            ok = SDL_PutAudioStreamData(stream, mix.data(), block);
        } else {
            Fold(mix.data(), stereo.data(), kFrames, mono);
            ok = SDL_PutAudioStreamData(stream, stereo.data(), block);
        }
        if (!ok) return;
    }
}

}  // namespace

bool IsSurround() { return g_surround; }

bool IsMono() { return g_mono; }

void SetOutputMode(uint32_t mode) {
    if (g_mode.exchange(mode) != mode) g_mode_changed = true;
}

void StartOutput(std::function<void(float*, uint32_t)> render) {
    std::promise<void> opened;
    std::future<void> known = opened.get_future();
    std::thread([render, opened = std::move(opened)]() mutable {
        if (!SDL_WasInit(SDL_INIT_AUDIO)) SDL_InitSubSystem(SDL_INIT_AUDIO);
        SDL_AudioStream* stream = Open();
        opened.set_value();
        for (;;) {
            if (stream) {
                Pump(stream, render);
                SDL_DestroyAudioStream(stream);
            } else {
                RenderUnheard(render);
            }
            stream = Open();
        }
    }).detach();
    known.wait();
}

}  // namespace audio
