#include "audio/AudioLatencyStats.h"

#include <algorithm>
#include <new>

AudioLatencyStats::~AudioLatencyStats() { for(auto* node=ownedResets_.load();node;){auto* next=node->ownedNext;delete node;node=next;} }

void AudioLatencyStats::ResetWriter(uint64_t nowMs, uint64_t warmupMs) noexcept {
    warmupUntil_ = nowMs + warmupMs; sum_ = count_ = 0; current_ = minimum_ = maximum_ = -1; buckets_ = {}; Publish();
}
void AudioLatencyStats::RequestReset(uint64_t nowMs, uint64_t warmupMs) noexcept {
    const uint64_t ticket=resetReservation_.fetch_add(1,std::memory_order_relaxed)+1;
    auto* request=new(std::nothrow) ResetRequest{ticket,nowMs,warmupMs}; if(!request)return;
    request->ownedNext=ownedResets_.load(std::memory_order_relaxed);
    while(!ownedResets_.compare_exchange_weak(request->ownedNext,request,std::memory_order_release,std::memory_order_relaxed)){}
    ResetRequest* latest=latestReset_.load(std::memory_order_acquire);
    while((!latest||latest->ticket<ticket)&&!latestReset_.compare_exchange_weak(latest,request,std::memory_order_release,std::memory_order_acquire)){}
}
void AudioLatencyStats::Publish() noexcept {
    generation_.fetch_add(1, std::memory_order_seq_cst);
    uint64_t recentSum=0,recentCount=0; const uint64_t nowSecond = current_ < 0 ? 0 : 0;
    (void)nowSecond;
    publishedCurrent_.store(current_, std::memory_order_seq_cst); publishedMinimum_.store(minimum_, std::memory_order_seq_cst); publishedMaximum_.store(maximum_, std::memory_order_seq_cst);
    publishedAverage_.store(count_ ? static_cast<int64_t>(sum_/count_) : -1, std::memory_order_seq_cst);
    for (const auto& bucket : buckets_) { recentSum += bucket.sum; recentCount += bucket.count; }
    publishedRecentAverage_.store(recentCount ? static_cast<int64_t>(recentSum/recentCount) : -1, std::memory_order_seq_cst);
    publishedSamples_.store(count_, std::memory_order_seq_cst); generation_.fetch_add(1, std::memory_order_seq_cst);
}
void AudioLatencyStats::Observe(uint32_t ring, uint32_t resampler, uint32_t padding, uint64_t nowMs) noexcept {
    const ResetRequest* requested=latestReset_.load(std::memory_order_acquire);
    if(requested&&requested->ticket!=processedReset_.load(std::memory_order_relaxed)){ResetWriter(requested->nowMs,requested->warmupMs);processedReset_.store(requested->ticket,std::memory_order_release);}
    if (nowMs < warmupUntil_) return;
    const int64_t value=(static_cast<int64_t>(ring)+resampler+padding)*1'000'000/48'000;
    current_=value; minimum_=minimum_<0?value:(std::min)(minimum_,value); maximum_=(std::max)(maximum_,value); sum_+=value; ++count_;
    const uint64_t second=nowMs/1000; auto& bucket=buckets_[second%buckets_.size()]; if(bucket.second!=second) bucket={second,0,0}; bucket.sum+=value; ++bucket.count;
    generation_.fetch_add(1, std::memory_order_seq_cst);
    uint64_t recentSum=0,recentCount=0; for(const auto& b:buckets_) if(second>=b.second&&second-b.second<10){recentSum+=b.sum;recentCount+=b.count;}
    publishedCurrent_.store(current_,std::memory_order_seq_cst); publishedMinimum_.store(minimum_,std::memory_order_seq_cst); publishedMaximum_.store(maximum_,std::memory_order_seq_cst); publishedAverage_.store(static_cast<int64_t>(sum_/count_),std::memory_order_seq_cst); publishedRecentAverage_.store(recentCount?static_cast<int64_t>(recentSum/recentCount):-1,std::memory_order_seq_cst); publishedSamples_.store(count_,std::memory_order_seq_cst);
    generation_.fetch_add(1,std::memory_order_seq_cst);
}
AudioLatencySnapshot AudioLatencyStats::Snapshot() const noexcept {
    for(int attempt=0;attempt<2;++attempt){const uint64_t before=generation_.load(std::memory_order_seq_cst); if(before&1)continue; AudioLatencySnapshot result{publishedCurrent_.load(std::memory_order_seq_cst),publishedMinimum_.load(std::memory_order_seq_cst),publishedMaximum_.load(std::memory_order_seq_cst),publishedAverage_.load(std::memory_order_seq_cst),publishedRecentAverage_.load(std::memory_order_seq_cst),publishedSamples_.load(std::memory_order_seq_cst)}; if(before==generation_.load(std::memory_order_seq_cst))return result;}
    return {};
}
