#pragma once

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

class PcmRingBuffer {
public:
    PcmRingBuffer(size_t capacityFrames, int channels, std::atomic<UINT32>& availableFrames,
                  std::atomic<uint64_t>& overrunFrames, std::atomic<uint64_t>& lastOverrunMs);
    void Push(const int16_t* samples, size_t frames, bool trackOverrun, uint64_t nowMs);
    size_t Pop(int16_t* output, size_t frames);
    size_t AvailableFrames() const;
    void Clear();
    uint64_t Overruns() const;
    uint64_t overruns() const { return Overruns(); }
private:
    std::vector<int16_t> data_; size_t capacity_; int channels_;
    std::atomic<UINT32>& availableStat_; std::atomic<uint64_t>& overrunStat_; std::atomic<uint64_t>& lastOverrunStat_;
    mutable std::mutex mutex_; size_t readFrame_ = 0, writeFrame_ = 0, available_ = 0;
    std::atomic<uint64_t> overruns_{0};
};
