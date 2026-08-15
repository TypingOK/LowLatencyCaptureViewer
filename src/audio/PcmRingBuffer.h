#pragma once

#include "audio/CaptureAudioFormat.h"

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

class PcmRingBuffer {
public:
    PcmRingBuffer(size_t capacityFrames, std::atomic<UINT32>& availableFrames,
                  std::atomic<uint64_t>& overrunFrames,
                  std::atomic<uint64_t>& lastOverrunMs);

    void Push(const int16_t* samples, size_t frames, bool trackOverrun, uint64_t nowMs);
    void PushConverted(const BYTE* source, size_t frames,
                       const CaptureAudioFormat& format, bool trackOverrun,
                       uint64_t nowMs);
    size_t Pop(int16_t* output, size_t frames);
    size_t AvailableFrames() const;
    void Clear();
    uint64_t Overruns() const;

private:
    static constexpr size_t kChannels = 2;

    void RecordOverrun(size_t droppedFrames, uint64_t nowMs);
    void MakeRoomForPush(size_t& frames, bool trackOverrun, uint64_t nowMs);

    std::vector<int16_t> data_;
    size_t capacity_;
    std::atomic<UINT32>& availableStat_;
    std::atomic<uint64_t>& overrunStat_;
    std::atomic<uint64_t>& lastOverrunStat_;
    mutable std::mutex mutex_;
    size_t readFrame_ = 0;
    size_t writeFrame_ = 0;
    size_t available_ = 0;
    std::atomic<uint64_t> overruns_{0};
};
