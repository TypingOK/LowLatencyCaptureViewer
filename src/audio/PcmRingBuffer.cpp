#include "audio/PcmRingBuffer.h"
#include <algorithm>

PcmRingBuffer::PcmRingBuffer(size_t capacityFrames, int channels, std::atomic<UINT32>& availableFrames,
                             std::atomic<uint64_t>& overrunFrames, std::atomic<uint64_t>& lastOverrunMs)
    : data_(capacityFrames * static_cast<size_t>(channels)), capacity_(capacityFrames), channels_(channels),
      availableStat_(availableFrames), overrunStat_(overrunFrames), lastOverrunStat_(lastOverrunMs) {}
void PcmRingBuffer::Push(const int16_t* samples, size_t frames, bool track, uint64_t nowMs) {
    if (!samples || !frames) return; std::lock_guard<std::mutex> lock(mutex_);
    if (frames >= capacity_) { const size_t drop = frames - capacity_; samples += drop * static_cast<size_t>(channels_); frames = capacity_; readFrame_=writeFrame_=available_=0; if (track && drop) { overruns_++; overrunStat_.fetch_add(drop, std::memory_order_relaxed); lastOverrunStat_.store(nowMs, std::memory_order_release); } }
    while (available_ + frames > capacity_) { const size_t drop=std::min(available_+frames-capacity_, available_); readFrame_=(readFrame_+drop)%capacity_; available_-=drop; if(track){overruns_++;overrunStat_.fetch_add(drop,std::memory_order_relaxed);lastOverrunStat_.store(nowMs,std::memory_order_release);} }
    for(size_t i=0;i<frames;++i) for(int c=0;c<channels_;++c) data_[((writeFrame_+i)%capacity_)*static_cast<size_t>(channels_)+static_cast<size_t>(c)]=samples[i*static_cast<size_t>(channels_)+static_cast<size_t>(c)];
    writeFrame_=(writeFrame_+frames)%capacity_; available_+=frames; availableStat_.store(static_cast<UINT32>(available_),std::memory_order_release);
}
size_t PcmRingBuffer::Pop(int16_t* output,size_t frames){if(!output)return 0;std::lock_guard<std::mutex> lock(mutex_);const size_t n=std::min(frames,available_);for(size_t i=0;i<n;++i)for(int c=0;c<channels_;++c)output[i*static_cast<size_t>(channels_)+static_cast<size_t>(c)]=data_[((readFrame_+i)%capacity_)*static_cast<size_t>(channels_)+static_cast<size_t>(c)];readFrame_=(readFrame_+n)%capacity_;available_-=n;availableStat_.store(static_cast<UINT32>(available_),std::memory_order_release);return n;}
size_t PcmRingBuffer::AvailableFrames()const{std::lock_guard<std::mutex> lock(mutex_);return available_;}
void PcmRingBuffer::Clear(){std::lock_guard<std::mutex> lock(mutex_);readFrame_=writeFrame_=available_=0;availableStat_.store(0,std::memory_order_release);}
uint64_t PcmRingBuffer::Overruns()const{return overruns_.load();}
