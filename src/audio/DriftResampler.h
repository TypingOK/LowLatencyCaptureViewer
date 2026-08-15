#pragma once
#include "audio/PcmRingBuffer.h"
class DriftResampler { public: DriftResampler(PcmRingBuffer& ring, std::atomic<UINT32>& buffered); size_t Render(int16_t* output,size_t frames,double ratio); size_t BufferedFrames()const; void Reset(); private: PcmRingBuffer& ring_; std::atomic<UINT32>& buffered_; std::vector<int16_t> source_,transfer_; double position_=0; bool primed_=false; size_t Append(size_t); void Compact(); static double WindowedSinc(double); };
