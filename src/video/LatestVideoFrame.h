#pragma once

#include "capture/DirectShowTypes.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>

class LatestVideoFrame {
public:
    LatestVideoFrame(size_t expectedBytes, HANDLE readyEvent,
                     std::atomic<uint64_t>& capturedFrames,
                     std::atomic<uint64_t>& replacedFrames);
    ~LatestVideoFrame();
    LatestVideoFrame(const LatestVideoFrame&) = delete;
    LatestVideoFrame& operator=(const LatestVideoFrame&) = delete;
    void Replace(IMediaSample* sample, bool trackStatistics);
    IMediaSample* Take(int64_t& arrivalUs);
    void Clear();
private:
    std::mutex mutex_;
    IMediaSample* latest_ = nullptr;
    size_t expectedBytes_ = 0;
    HANDLE readyEvent_ = nullptr;
    int64_t latestArrivalUs_ = 0;
    std::atomic<uint64_t>& capturedFrames_;
    std::atomic<uint64_t>& replacedFrames_;
};
