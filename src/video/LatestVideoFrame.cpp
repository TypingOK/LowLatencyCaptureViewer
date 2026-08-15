#include "video/LatestVideoFrame.h"

#include <chrono>

LatestVideoFrame::LatestVideoFrame(size_t expectedBytes, HANDLE readyEvent,
                                   std::atomic<uint64_t>& capturedFrames,
                                   std::atomic<uint64_t>& replacedFrames)
    : expectedBytes_(expectedBytes), readyEvent_(readyEvent),
      capturedFrames_(capturedFrames), replacedFrames_(replacedFrames) {}

LatestVideoFrame::~LatestVideoFrame() { Clear(); }

void LatestVideoFrame::Replace(IMediaSample* sample, bool trackStatistics) {
    if (!sample || sample->GetActualDataLength() <= 0 ||
        (expectedBytes_ != 0 && sample->GetActualDataLength() < static_cast<long>(expectedBytes_))) return;
    const int64_t arrivalUs = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    sample->AddRef();
    IMediaSample* replaced = nullptr;
    { std::lock_guard<std::mutex> lock(mutex_); replaced = latest_; latest_ = sample; latestArrivalUs_ = arrivalUs; }
    if (replaced) { replaced->Release(); if (trackStatistics) replacedFrames_.fetch_add(1, std::memory_order_relaxed); }
    if (trackStatistics) capturedFrames_.fetch_add(1, std::memory_order_relaxed);
    if (readyEvent_) SetEvent(readyEvent_);
}

IMediaSample* LatestVideoFrame::Take(int64_t& arrivalUs) {
    std::lock_guard<std::mutex> lock(mutex_);
    IMediaSample* sample = latest_; latest_ = nullptr;
    if (sample) arrivalUs = latestArrivalUs_;
    return sample;
}

void LatestVideoFrame::Clear() {
    IMediaSample* sample = nullptr;
    { std::lock_guard<std::mutex> lock(mutex_); sample = latest_; latest_ = nullptr; }
    if (sample) sample->Release();
}
