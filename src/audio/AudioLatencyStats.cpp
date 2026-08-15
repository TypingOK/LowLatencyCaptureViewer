#include "audio/AudioLatencyStats.h"
#include <algorithm>
void AudioLatencyStats::Reset(uint64_t nowMs,uint64_t warmupMs){warmupUntil_=nowMs+warmupMs;sum_=count_=0;current_=min_=max_=-1;buckets_={};}
void AudioLatencyStats::Observe(uint32_t ring,uint32_t resampler,uint32_t padding,uint64_t nowMs){if(nowMs<warmupUntil_)return;const int64_t v=(static_cast<int64_t>(ring)+resampler+padding)*1000000/48000;current_=v;min_=min_<0?v:(std::min)(min_,v);max_=(std::max)(max_,v);sum_+=v;++count_;auto& b=buckets_[(nowMs/1000)%buckets_.size()];if(b.second!=nowMs/1000)b={nowMs/1000,0,0};b.sum+=v;++b.count;}
AudioLatencySnapshot AudioLatencyStats::Snapshot(uint64_t nowMs)const{AudioLatencySnapshot s{current_,min_,max_,count_?static_cast<int64_t>(sum_/count_):-1,-1,count_};uint64_t sum=0,count=0;for(auto b:buckets_)if(nowMs/1000>=b.second&&nowMs/1000-b.second<10){sum+=b.sum;count+=b.count;}s.recentAverageUs=count?static_cast<int64_t>(sum/count):-1;return s;}
