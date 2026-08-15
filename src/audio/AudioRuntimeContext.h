#pragma once
#include "audio/PcmRingBuffer.h"
#include <atomic>
#include <cstdint>

class AudioLatencyStats;
class AudioMixControls;
struct AudioMeterState;

struct AudioRuntimeContext {
    PcmRingBuffer& ring;
    std::atomic<UINT32>& actualBufferFrames;
    std::atomic<UINT32>& wasapiPaddingFrames;
    std::atomic<UINT32>& capturePacketFrames;
    std::atomic<UINT32>& ringFrames;
    std::atomic<UINT32>& resamplerFrames;
    std::atomic<UINT32>& minimumPreRenderFrames;
    std::atomic<UINT32>& queueTargetFrames;
    std::atomic<int>& resamplePpm;
    std::atomic<uint64_t>& resampledOutputFrames;
    std::atomic<uint64_t>& underrunFrames;
    std::atomic<uint64_t>& lastUnderrunMs;
    std::atomic<uint64_t>& lastCaptureCallbackMs;
    std::atomic<uint64_t>& latePacketUnderruns;
    std::atomic<uint64_t>& resamplerUnderruns;
    std::atomic<uint64_t>& defaultEndpointGeneration;
    std::atomic<uint64_t>& underruns;
    std::atomic<uint64_t>& trackingStartMs;
    std::atomic<uint64_t>& overlayGeneration;
    AudioLatencyStats& latencyStats;
    AudioMixControls& mixControls;
    std::atomic<uint64_t>& clippedFrames;
    AudioMeterState& meters;
};
