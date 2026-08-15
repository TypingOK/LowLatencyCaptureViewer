#pragma once

#include "audio/AudioLatencyStats.h"
#include "audio/AudioMeterState.h"
#include "audio/AudioMixer.h"
#include "audio/SpectrumAnalyzer.h"
#include "config/AppSettings.h"

#include <atomic>
#include <windows.h>
class WasapiRenderer;

struct AudioMixerRuntime {
    AppSettings& settings;
    AudioMixControls& controls;
    SpectrumSampleTap& spectrumTap;
    AudioMeterState& meters;
    AudioLatencyStats& latencyStats;
    std::atomic<bool>& running;
    std::atomic<bool>& restartToSettings;
    std::atomic<UINT32>& capturePacketFrames;
    std::atomic<int64_t>& captureIntervalUs;
    std::atomic<UINT32>& ringFrames;
    std::atomic<UINT32>& resamplerFrames;
    std::atomic<UINT32>& wasapiPaddingFrames;
    std::atomic<UINT32>& actualBufferFrames;
    std::atomic<int>& resamplePpm;
    std::atomic<uint64_t>& underruns;
    std::atomic<uint64_t>& overruns;
    std::atomic<uint64_t>& latePackets;
    std::atomic<uint64_t>& clippedFrames;
    std::wstring captureAudioName;
    std::wstring outputName;
    WasapiRenderer* renderer = nullptr;
};

HWND CreateAudioMixerWindow(HINSTANCE instance, AudioMixerRuntime& runtime);
void DestroyAudioMixerWindow(HWND window) noexcept;
