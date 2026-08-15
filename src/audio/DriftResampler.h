#pragma once

#include "audio/PcmRingBuffer.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

class DriftResampler {
public:
    DriftResampler(PcmRingBuffer& ring, std::atomic<UINT32>& bufferedFrames);

    size_t Render(int16_t* output, size_t frames, double ratio);
    size_t BufferedFrames() const;
    void Reset();

private:
    size_t Append(size_t wantedFrames);
    void Compact();
    static double WindowedSinc(double x);

    PcmRingBuffer& ring_;
    std::atomic<UINT32>& bufferedStat_;
    std::vector<int16_t> source_;
    std::vector<int16_t> transfer_;
    double position_ = 0.0;
    bool primed_ = false;
};
