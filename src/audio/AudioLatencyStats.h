#pragma once
#include <array>
#include <cstdint>
struct AudioLatencySnapshot { int64_t currentUs=-1, minimumUs=-1, maximumUs=-1, averageUs=-1, recentAverageUs=-1; uint64_t samples=0; };
class AudioLatencyStats { public: void Reset(uint64_t nowMs,uint64_t warmupMs); void Observe(uint32_t ringFrames,uint32_t resamplerFrames,uint32_t paddingFrames,uint64_t nowMs); AudioLatencySnapshot Snapshot(uint64_t nowMs) const; private: struct Bucket{uint64_t second=0,sum=0,count=0;}; uint64_t warmupUntil_=0,sum_=0,count_=0; int64_t current_=-1,min_=-1,max_=-1; std::array<Bucket,10> buckets_{}; };
