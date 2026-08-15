#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>

struct AudioMeterState {
    std::atomic<bool> enabled{false};
    std::atomic<uint16_t> leftPeak{0};
    std::atomic<uint16_t> rightPeak{0};
};

struct StereoPeaks { uint16_t left = 0; uint16_t right = 0; };

inline uint16_t PeakMagnitude(int16_t sample) noexcept {
    if (sample == std::numeric_limits<int16_t>::min()) return 32768;
    return static_cast<uint16_t>(sample < 0 ? -sample : sample);
}

inline void AccumulateStereoPeaks(StereoPeaks& peaks, int16_t left,
                                  int16_t right) noexcept {
    const uint16_t leftMagnitude = PeakMagnitude(left);
    const uint16_t rightMagnitude = PeakMagnitude(right);
    if (leftMagnitude > peaks.left) peaks.left = leftMagnitude;
    if (rightMagnitude > peaks.right) peaks.right = rightMagnitude;
}

inline StereoPeaks MeasureStereoPeaks(const int16_t* interleaved,
                                      size_t frames, bool enabled) noexcept {
    StereoPeaks peaks{};
    if (!enabled) return peaks;
    for (size_t frame = 0; frame < frames; ++frame)
        AccumulateStereoPeaks(peaks, interleaved[frame * 2], interleaved[frame * 2 + 1]);
    return peaks;
}
