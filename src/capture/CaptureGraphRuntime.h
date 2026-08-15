#pragma once

#include "app/AppTypes.h"
#include "config/AppSettings.h"

#include <atomic>
#include <string>

class PcmRingBuffer;

struct CaptureGraphRuntime {
    AppSettings& settings;
    PcmRingBuffer& ring;
    std::atomic<bool>& running;
    std::atomic<bool>& captureAudioAvailable;
    std::atomic<HRESULT>& captureFailureHr;
    std::atomic<bool>& directVideoActive;
    std::atomic<bool>& osdVisible;
    std::atomic<uint64_t>& overlayGeneration;
    std::atomic<uint64_t>& overlayRenderedFrames;
    std::atomic<uint64_t>& volumeHudUntilMs;
    std::atomic<TransientHudContent>& transientHudContent;
    std::atomic<bool>& fullscreen;
    std::atomic<uint64_t>& outputConfigurationGeneration;
    std::atomic<int>& volumePercent;
    std::atomic<int>& activePixelFormat;
    std::atomic<UINT32>& videoStride;
    std::atomic<int>& videoConfiguredFps;
    std::atomic<bool>& videoTearing;
    std::atomic<int64_t>& videoAppLatencyUs;
    std::atomic<uint64_t>& videoCapturedFrames;
    std::atomic<uint64_t>& videoPresentedFrames;
    std::atomic<uint64_t>& videoReplacedFrames;
    std::atomic<UINT32>& audioCapturePacketFrames;
    std::atomic<int64_t>& audioCaptureIntervalUs;
    std::atomic<uint64_t>& audioCaptureIntervalTotalUs;
    std::atomic<uint64_t>& audioCaptureCallbacks;
    std::atomic<uint64_t>& audioCaptureFrames;
    std::atomic<uint64_t>& audioMonitorStartMs;
    std::atomic<uint64_t>& audioLastCaptureCallbackMs;
    std::atomic<uint64_t>& audioTrackingStartMs;
    std::atomic<LONG>& audioCaptureAllocatorFrames;
    std::atomic<LONG>& audioCaptureAllocatorBuffers;
    std::wstring& activeCaptureDeviceName;
    std::wstring& activeCaptureAudioDeviceName;
    const VideoPresetInfo& (*currentVideoPreset)();
    int (*requestedVideoFrameRate)();
    void (*updateConfiguredVideoTitle)(HWND, int);
    bool (*osdTrackingActive)();
    std::wstring (*buildRuntimeOsdText)(int, int);
    bool (*isEnglishUi)();
};

bool RunCaptureGraph(HWND host, CaptureGraphRuntime& runtime);
