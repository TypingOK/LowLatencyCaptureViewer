#pragma once

#include <atomic>
#include <cstdint>
#include <limits>

struct AudioMeterState {
    std::atomic<bool> enabled{false};
    std::atomic<uint16_t> leftPeak{0};
    std::atomic<uint16_t> rightPeak{0};
};

inline uint16_t PeakMagnitude(int16_t sample) noexcept {
    if (sample == std::numeric_limits<int16_t>::min()) return 32768;
    return static_cast<uint16_t>(sample < 0 ? -sample : sample);
}
