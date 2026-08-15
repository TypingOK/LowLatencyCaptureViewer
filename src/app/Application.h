#pragma once

#include <windows.h>
#include <atomic>

#include "capture/CaptureGraphRuntime.h"
#include "ui/ViewerWindowState.h"
#include "audio/AudioMixer.h"
#include "audio/AudioLatencyStats.h"
#include "audio/AudioMeterState.h"
#include "audio/SpectrumAnalyzer.h"
#include "app/ApplicationState.h"

class WasapiRenderer;

struct LaunchOptions {
    bool smokeTest = false;
    bool longSmokeTest = false;
    bool overlaySmokeTest = false;
    bool forceSettings = false;
    bool audioMixerSmokeTest = false;
};

LaunchOptions ParseLaunchOptions(PCWSTR commandLine);
bool ShouldShowStartupSettings(const LaunchOptions& options,
                               bool shiftLaunch,
                               bool skipStartupSettings);

struct ApplicationRuntime {
    CaptureGraphRuntime& capture;
    std::atomic<bool>& restartToSettings;
    std::atomic<uint64_t>& osdTrackingStartMs;
    std::atomic<UINT32>& audioActualBufferFrames;
    std::atomic<UINT32>& audioWasapiPaddingFrames;
    std::atomic<UINT32>& audioRingFrames;
    std::atomic<UINT32>& audioResamplerFrames;
    std::atomic<UINT32>& audioMinimumPreRenderFrames;
    std::atomic<UINT32>& audioQueueTargetFrames;
    std::atomic<int>& audioResamplePpm;
    std::atomic<uint64_t>& audioResampledOutputFrames;
    std::atomic<uint64_t>& audioUnderrunFrames;
    std::atomic<uint64_t>& audioOverrunFrames;
    std::atomic<uint64_t>& audioLastUnderrunMs;
    std::atomic<uint64_t>& audioLatePacketUnderruns;
    std::atomic<uint64_t>& audioResamplerUnderruns;
    std::atomic<uint64_t>& defaultAudioEndpointGeneration;
    std::atomic<uint64_t>& underruns;
    AudioMixControls& audioMixControls;
    std::atomic<uint64_t>& audioClippedFrames;
    AudioLatencyStats& audioLatencyStats;
    AudioMeterState& audioMeters;
    SpectrumSampleTap& spectrumTap;
    WasapiRenderer*& activeWasapiRenderer;
    HWND& videoHost;
    ViewerWindowState& viewerWindow;
    std::atomic<bool>& fullscreen;
    std::atomic<uint64_t>& outputConfigurationGeneration;
    std::atomic<TransientHudContent>& transientHudContent;
    OwnedManualResetEvent& audioOnlyStopEvent;
};

int RunApplication(HINSTANCE instance, PCWSTR commandLine, int show,
                   ApplicationRuntime& runtime);
