#include "audio/DriftResampler.h"

#include <algorithm>
#include <climits>
#include <cmath>

namespace {
constexpr size_t kChannels = 2;
constexpr int kHalfTaps = 8;
constexpr size_t kHistoryFrames = 16;
constexpr double kPi = 3.14159265358979323846;
}  // namespace

DriftResampler::DriftResampler(PcmRingBuffer& ring, std::atomic<UINT32>& bufferedFrames)
    : ring_(ring), bufferedStat_(bufferedFrames) {}

double DriftResampler::WindowedSinc(double x) {
    if (std::abs(x) >= kHalfTaps) {
        return 0.0;
    }
    if (std::abs(x) < 1e-12) {
        return 1.0;
    }
    const double radians = kPi * x;
    return std::sin(radians) / radians *
           (std::sin(radians / kHalfTaps) / (radians / kHalfTaps));
}

size_t DriftResampler::Append(size_t wantedFrames) {
    const size_t availableFrames = std::min(wantedFrames, ring_.AvailableFrames());
    if (availableFrames == 0) {
        return 0;
    }

    transfer_.resize(availableFrames * kChannels);
    const size_t poppedFrames = ring_.Pop(transfer_.data(), availableFrames);
    source_.insert(source_.end(), transfer_.begin(),
                   transfer_.begin() + static_cast<ptrdiff_t>(poppedFrames * kChannels));
    return poppedFrames;
}

size_t DriftResampler::Render(int16_t* output, size_t frames, double ratio) {
    if (!output || frames == 0) {
        return 0;
    }

    ratio = std::clamp(ratio, 0.999, 1.001);
    if (!primed_) {
        if (Append(frames + kHalfTaps * 2 + 2) == 0) {
            return 0;
        }
        const int16_t firstLeft = source_[0];
        const int16_t firstRight = source_[1];
        source_.insert(source_.begin(), kHistoryFrames * kChannels, 0);
        for (size_t frame = 0; frame < kHistoryFrames; ++frame) {
            source_[frame * kChannels] = firstLeft;
            source_[frame * kChannels + 1] = firstRight;
        }
        position_ = static_cast<double>(kHistoryFrames);
        primed_ = true;
    }

    const size_t requiredFrames =
        static_cast<size_t>(std::floor(position_ + ratio * (frames - 1))) + 1;
    if (requiredFrames > source_.size() / kChannels) {
        Append(requiredFrames - source_.size() / kChannels);
    }

    size_t producedFrames = 0;
    const size_t sourceFrames = source_.size() / kChannels;
    while (producedFrames < frames) {
        const double samplePosition = position_ - kHalfTaps;
        const size_t centerFrame = static_cast<size_t>(std::floor(samplePosition));
        if (centerFrame < static_cast<size_t>(kHalfTaps - 1) ||
            centerFrame + kHalfTaps >= sourceFrames) {
            break;
        }

        const double fraction = samplePosition - centerFrame;
        for (size_t channel = 0; channel < kChannels; ++channel) {
            double sum = 0.0;
            double normalization = 0.0;
            for (int tap = -kHalfTaps + 1; tap <= kHalfTaps; ++tap) {
                const double weight = WindowedSinc(tap - fraction);
                const size_t sourceFrame = static_cast<size_t>(
                    static_cast<ptrdiff_t>(centerFrame) + tap);
                sum += source_[sourceFrame * kChannels + channel] * weight;
                normalization += weight;
            }
            const double sample = normalization != 0.0 ? sum / normalization : sum;
            output[producedFrames * kChannels + channel] = static_cast<int16_t>(
                std::lround(std::clamp(sample, double(INT16_MIN), double(INT16_MAX))));
        }

        ++producedFrames;
        position_ += ratio;
    }

    Compact();
    bufferedStat_.store(
        static_cast<UINT32>(std::min(BufferedFrames(), size_t(UINT32_MAX))),
        std::memory_order_release);
    return producedFrames;
}

size_t DriftResampler::BufferedFrames() const {
    const size_t sourceFrames = source_.size() / kChannels;
    const size_t consumedFrames = static_cast<size_t>(std::floor(position_));
    return sourceFrames > consumedFrames ? sourceFrames - consumedFrames : 0;
}

void DriftResampler::Compact() {
    const size_t consumedFrames = static_cast<size_t>(std::floor(position_));
    if (consumedFrames <= kHistoryFrames) {
        return;
    }
    const size_t discardedFrames = consumedFrames - kHistoryFrames;
    source_.erase(source_.begin(),
                  source_.begin() + static_cast<ptrdiff_t>(discardedFrames * kChannels));
    position_ -= static_cast<double>(discardedFrames);
}

void DriftResampler::Reset() {
    source_.clear();
    transfer_.clear();
    position_ = 0.0;
    primed_ = false;
    bufferedStat_.store(0, std::memory_order_release);
}
