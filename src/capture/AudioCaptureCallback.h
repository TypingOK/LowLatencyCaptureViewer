#pragma once

#include "audio/CaptureAudioFormat.h"
#include "capture/DirectShowTypes.h"

#include <atomic>
#include <cstdint>

class PcmRingBuffer;

struct AudioCaptureStats {
    std::atomic<UINT32>& packetFrames;
    std::atomic<int64_t>& intervalUs;
    std::atomic<uint64_t>& intervalTotalUs;
    std::atomic<uint64_t>& callbacks;
    std::atomic<uint64_t>& frames;
    std::atomic<uint64_t>& monitorStartMs;
    std::atomic<uint64_t>& lastCallbackMs;
};

ISampleGrabberCB* CreateAudioCaptureCallback(PcmRingBuffer& ring,
                                             AudioCaptureStats stats,
                                             std::atomic<uint64_t>& trackingStartMs,
                                             CaptureAudioFormat format);
