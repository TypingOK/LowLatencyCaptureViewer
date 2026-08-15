#include "audio/AudioLatencyStats.h"

#include <algorithm>

void AudioLatencyStats::ResetWriter(uint64_t nowMs, uint64_t warmupMs) noexcept {
    warmupUntil_ = nowMs + warmupMs; sum_ = count_ = 0; current_ = minimum_ = maximum_ = -1; buckets_ = {}; Publish();
}
void AudioLatencyStats::RequestReset(uint64_t nowMs, uint64_t warmupMs) noexcept {
    const uint64_t ticket = resetReservation_.fetch_add(1, std::memory_order_relaxed) + 1;
    auto& slot = resetSlots_[ticket % resetSlots_.size()];
    slot.nowMs.store(nowMs, std::memory_order_relaxed);
    slot.warmupMs.store(warmupMs, std::memory_order_relaxed);
    slot.ready.store(ticket, std::memory_order_release);
    uint64_t published = resetRequest_.load(std::memory_order_relaxed);
    while (published < ticket && !resetRequest_.compare_exchange_weak(
        published, ticket, std::memory_order_release, std::memory_order_relaxed)) {}
}
void AudioLatencyStats::Publish() noexcept {
    generation_.fetch_add(1, std::memory_order_relaxed);
    uint64_t recentSum=0,recentCount=0; const uint64_t nowSecond = current_ < 0 ? 0 : 0;
    (void)nowSecond;
    publishedCurrent_.store(current_, std::memory_order_relaxed); publishedMinimum_.store(minimum_, std::memory_order_relaxed); publishedMaximum_.store(maximum_, std::memory_order_relaxed);
    publishedAverage_.store(count_ ? static_cast<int64_t>(sum_/count_) : -1, std::memory_order_relaxed);
    for (const auto& bucket : buckets_) { recentSum += bucket.sum; recentCount += bucket.count; }
    publishedRecentAverage_.store(recentCount ? static_cast<int64_t>(recentSum/recentCount) : -1, std::memory_order_relaxed);
    publishedSamples_.store(count_, std::memory_order_relaxed); generation_.fetch_add(1, std::memory_order_release);
}
void AudioLatencyStats::Observe(uint32_t ring, uint32_t resampler, uint32_t padding, uint64_t nowMs) noexcept {
    const uint64_t requested = resetRequest_.load(std::memory_order_acquire);
    if (requested != processedReset_.load(std::memory_order_relaxed)) {
        auto& slot=resetSlots_[requested%resetSlots_.size()];
        if(slot.ready.load(std::memory_order_acquire)==requested) {
            const uint64_t now=slot.nowMs.load(std::memory_order_relaxed), warmup=slot.warmupMs.load(std::memory_order_relaxed);
            if(slot.ready.load(std::memory_order_acquire)==requested) {
                ResetWriter(now,warmup); processedReset_.store(requested,std::memory_order_release);
            }
        }
    }
    if (nowMs < warmupUntil_) return;
    const int64_t value=(static_cast<int64_t>(ring)+resampler+padding)*1'000'000/48'000;
    current_=value; minimum_=minimum_<0?value:(std::min)(minimum_,value); maximum_=(std::max)(maximum_,value); sum_+=value; ++count_;
    const uint64_t second=nowMs/1000; auto& bucket=buckets_[second%buckets_.size()]; if(bucket.second!=second) bucket={second,0,0}; bucket.sum+=value; ++bucket.count;
    generation_.fetch_add(1, std::memory_order_relaxed);
    uint64_t recentSum=0,recentCount=0; for(const auto& b:buckets_) if(second>=b.second&&second-b.second<10){recentSum+=b.sum;recentCount+=b.count;}
    publishedCurrent_.store(current_,std::memory_order_relaxed); publishedMinimum_.store(minimum_,std::memory_order_relaxed); publishedMaximum_.store(maximum_,std::memory_order_relaxed); publishedAverage_.store(static_cast<int64_t>(sum_/count_),std::memory_order_relaxed); publishedRecentAverage_.store(recentCount?static_cast<int64_t>(recentSum/recentCount):-1,std::memory_order_relaxed); publishedSamples_.store(count_,std::memory_order_relaxed);
    generation_.fetch_add(1,std::memory_order_release);
}
AudioLatencySnapshot AudioLatencyStats::Snapshot() const noexcept {
    for(int attempt=0;attempt<2;++attempt){const uint64_t before=generation_.load(std::memory_order_acquire); if(before&1)continue; AudioLatencySnapshot result{publishedCurrent_.load(std::memory_order_relaxed),publishedMinimum_.load(std::memory_order_relaxed),publishedMaximum_.load(std::memory_order_relaxed),publishedAverage_.load(std::memory_order_relaxed),publishedRecentAverage_.load(std::memory_order_relaxed),publishedSamples_.load(std::memory_order_relaxed)}; if(before==generation_.load(std::memory_order_acquire))return result;}
    return {};
}
