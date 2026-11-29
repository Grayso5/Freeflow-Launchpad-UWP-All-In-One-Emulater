// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-2.0-or-later
//
// FreeFlow audio plugin: the N64 Audio Interface played through XAudio2.
//
// The core hands over the AI registers. Whenever the game starts a new buffer (AiLenChanged)
// the 16-bit stereo samples are read from RDRAM (the N64 stores them big-endian, word-swapped),
// queued on an XAudio2 source voice at the DAC rate, and the AI "length remaining" register is
// answered from what is still queued, which is what keeps the game's own audio timing right.

#include <xaudio2.h>

#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

#include <Project64-plugin-spec/Audio.h>

namespace
{
AUDIO_INFO g_info = {};
IXAudio2 * g_xaudio = nullptr;
IXAudio2MasteringVoice * g_master = nullptr;
IXAudio2SourceVoice * g_voice = nullptr;
uint32_t g_rate = 0;
uint32_t g_system = 0;
std::atomic<float> g_volume{1.0f};
std::atomic<uint64_t> g_pushed_frames{0};
std::atomic<float> g_peak{0.0f};
std::atomic<bool> g_sync{true};

constexpr int kBuffers = 64;
std::vector<int16_t> g_buffers[kBuffers];
uint64_t g_submitted = 0;
size_t g_buffer_frames[kBuffers] = {};
std::mutex g_mutex;

constexpr uint32_t kNtscClock = 48681812;
constexpr uint32_t kPalClock = 49656530;
constexpr uint32_t kMpalClock = 48628316;

bool EnsureVoice(uint32_t rate)
{
    if (g_voice && g_rate == rate)
        return true;
    if (g_voice)
    {
        g_voice->DestroyVoice();
        g_voice = nullptr;
    }
    if (!g_xaudio)
    {
        if (FAILED(XAudio2Create(&g_xaudio, 0, XAUDIO2_DEFAULT_PROCESSOR)))
            return false;
        if (FAILED(g_xaudio->CreateMasteringVoice(&g_master)))
            return false;
    }
    WAVEFORMATEX format = {};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 2;
    format.nSamplesPerSec = rate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 4;
    format.nAvgBytesPerSec = rate * 4;
    if (FAILED(g_xaudio->CreateSourceVoice(&g_voice, &format, 0, 4.0f)))
        return false;
    g_voice->SetVolume(g_volume.load());
    g_voice->Start();
    g_rate = rate;
    return true;
}

size_t QueuedFrames()
{
    if (!g_voice)
        return 0;
    XAUDIO2_VOICE_STATE state = {};
    g_voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
    size_t frames = 0;
    for (UINT32 i = 0; i < state.BuffersQueued && i < g_submitted; ++i)
        frames += g_buffer_frames[(g_submitted - 1 - i) % kBuffers];
    return frames;
}
}  // namespace

EXPORT void CALL GetDllInfo(PLUGIN_INFO * PluginInfo)
{
    PluginInfo->Version = AUDIO_SPECS_VERSION;
    PluginInfo->Type = PLUGIN_TYPE_AUDIO;
    strncpy(PluginInfo->Name, "FreeFlow Audio (XAudio2)", sizeof(PluginInfo->Name));
}

EXPORT int32_t CALL InitiateAudio(AUDIO_INFO Audio_Info)
{
    g_info = Audio_Info;
    return 1;
}

EXPORT void CALL PluginLoaded(void) {}
EXPORT void CALL RomOpen(void) {}
EXPORT void CALL RomClosed(void)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_voice)
    {
        g_voice->Stop();
        g_voice->FlushSourceBuffers();
        g_voice->Start();
    }
}

EXPORT void CALL CloseDLL(void)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_voice)
    {
        g_voice->DestroyVoice();
        g_voice = nullptr;
    }
    if (g_master)
    {
        g_master->DestroyVoice();
        g_master = nullptr;
    }
    if (g_xaudio)
    {
        g_xaudio->Release();
        g_xaudio = nullptr;
    }
    g_rate = 0;
}

EXPORT void CALL AiDacrateChanged(int32_t SystemType)
{
    g_system = (uint32_t)SystemType;
    if (!g_info.AI_DACRATE_REG)
        return;
    const uint32_t clock = SystemType == 1 ? kPalClock : SystemType == 2 ? kMpalClock : kNtscClock;
    const uint32_t divider = *g_info.AI_DACRATE_REG + 1;
    const uint32_t rate = std::max(8000u, std::min(clock / divider, 96000u));
    std::lock_guard<std::mutex> lock(g_mutex);
    EnsureVoice(rate);
}

EXPORT void CALL AiLenChanged(void)
{
    if (!g_info.AI_LEN_REG || !g_info.AI_DRAM_ADDR_REG || !g_info.RDRAM)
        return;
    const uint32_t length = *g_info.AI_LEN_REG & 0x3FFF8;
    if (length == 0)
        return;
    const uint32_t address = *g_info.AI_DRAM_ADDR_REG & 0xFFFFF8;
    const size_t frames = length / 4;

    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_voice)
    {
        if (g_info.AI_DACRATE_REG)
            AiDacrateChanged((int32_t)g_system);
        if (!g_voice)
            return;
    }
    XAUDIO2_VOICE_STATE state = {};
    g_voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
    if (state.BuffersQueued >= kBuffers - 1)
        return;  // the game is far ahead; drop rather than block the CPU thread

    const int slot = (int)(g_submitted % kBuffers);
    std::vector<int16_t> & buffer = g_buffers[slot];
    buffer.resize(frames * 2);
    // RDRAM is stored with each 32-bit word byte-swapped; the AI data is L/R 16-bit pairs.
    const uint32_t * source = (const uint32_t *)(g_info.RDRAM + address);
    float peak = 0.0f;
    for (size_t i = 0; i < frames; ++i)
    {
        const uint32_t word = source[i];
        const int16_t left = (int16_t)(word >> 16);
        const int16_t right = (int16_t)(word & 0xFFFF);
        buffer[i * 2] = left;
        buffer[i * 2 + 1] = right;
        if ((i & 15) == 0)
            peak = std::max(peak, std::abs((int)left) / 32768.0f);
    }
    g_buffer_frames[slot] = frames;
    XAUDIO2_BUFFER xbuffer = {};
    xbuffer.AudioBytes = (UINT32)(buffer.size() * sizeof(int16_t));
    xbuffer.pAudioData = (const BYTE *)buffer.data();
    if (SUCCEEDED(g_voice->SubmitSourceBuffer(&xbuffer)))
    {
        ++g_submitted;
        g_pushed_frames += frames;
        g_peak = std::max(g_peak.load(), peak);
    }
    // Pace the game to the sound card (Project64 skips its own frame limiter when it syncs to audio):
    // wait here while more than ~90 ms of sound is queued. Bounded so a stalled device cannot freeze the game.
    if (g_sync.load())
    {
        const size_t limit = (size_t)g_rate * 9 / 100;
        for (int i = 0; i < 100 && QueuedFrames() > limit; ++i)
        {
            g_mutex.unlock();
            Sleep(2);
            g_mutex.lock();
            if (!g_voice)
                break;
        }
    }
}

EXPORT uint32_t CALL AiReadLength(void)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return (uint32_t)(QueuedFrames() * 4);
}

EXPORT void CALL AiUpdate(int32_t) {}
EXPORT void CALL ProcessAList(void) {}
EXPORT void CALL DllAbout(void *) {}
EXPORT void CALL DllConfig(void *) {}
EXPORT void CALL DllTest(void *) {}

// FreeFlow extensions, called by ff_core_n64.dll through GetProcAddress.
EXPORT void CALL FF_SetVolume(float volume)
{
    g_volume = std::max(0.0f, std::min(volume, 1.0f));
    if (g_voice)
        g_voice->SetVolume(g_volume.load());
}

EXPORT void CALL FF_SetSync(int on)
{
    g_sync = on != 0;
}

EXPORT void CALL FF_GetStats(uint64_t * frames, float * peak, uint32_t * rate)
{
    *frames = g_pushed_frames.load();
    *peak = g_peak.load();
    *rate = g_rate;
}
