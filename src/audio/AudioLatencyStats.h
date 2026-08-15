#pragma once

#include <array>
#include <atomic>
#include <cstdint>

struct AudioLatencySnapshot { int64_t currentUs=-1, minimumUs=-1, maximumUs=-1, averageUs=-1, recentAverageUs=-1; uint64_t samples=0; };

class AudioLatencyStats {
public:
    ~AudioLatencyStats();
    void RequestReset(uint64_t nowMs, uint64_t warmupMs) noexcept;
    void Observe(uint32_t ringFrames, uint32_t resamplerFrames, uint32_t paddingFrames, uint64_t nowMs) noexcept;
    AudioLatencySnapshot Snapshot() const noexcept;
    AudioLatencySnapshot Snapshot(uint64_t) const noexcept { return Snapshot(); }
private:
    struct Bucket { uint64_t second=0, sum=0, count=0; };
    struct ResetRequest { uint64_t ticket, nowMs, warmupMs; ResetRequest* ownedNext=nullptr; };
    void ResetWriter(uint64_t nowMs, uint64_t warmupMs) noexcept;
    void Publish() noexcept;
    uint64_t warmupUntil_=0, sum_=0, count_=0;
    int64_t current_=-1, minimum_=-1, maximum_=-1;
    std::array<Bucket, 10> buckets_{};
    std::atomic<uint64_t> resetReservation_{0}, processedReset_{0};
    std::atomic<ResetRequest*> latestReset_{nullptr}, ownedResets_{nullptr};
    std::atomic<uint64_t> generation_{0}, publishedSamples_{0};
    std::atomic<int64_t> publishedCurrent_{-1}, publishedMinimum_{-1}, publishedMaximum_{-1}, publishedAverage_{-1}, publishedRecentAverage_{-1};
};
