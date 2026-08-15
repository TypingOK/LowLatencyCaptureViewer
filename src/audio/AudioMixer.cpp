#include "audio/AudioMixer.h"

#include <algorithm>
#include <climits>
#include <cmath>

void AudioMixControls::Set(AudioMixSnapshot snapshot) {
    master_.store(snapshot.masterPercent, std::memory_order_release);
    left_.store(snapshot.leftPercent, std::memory_order_release);
    right_.store(snapshot.rightPercent, std::memory_order_release);
    mode_.store(snapshot.channelMode, std::memory_order_release);
    muted_.store(snapshot.muted, std::memory_order_release);
}
AudioMixSnapshot AudioMixControls::Load() const {
    return {master_.load(std::memory_order_acquire), left_.load(std::memory_order_acquire), right_.load(std::memory_order_acquire), mode_.load(std::memory_order_acquire), muted_.load(std::memory_order_acquire)};
}
bool RequiresChannelMix(const AudioMixSnapshot& c) noexcept {
    return c.leftPercent != 100 || c.rightPercent != 100 ||
        c.channelMode != AudioChannelMode::Stereo || c.muted;
}

AudioMixFrameResult MixStereoFrame(int16_t left, int16_t right,
                                   const AudioMixSnapshot& c,
                                   double masterGain) noexcept {
    const int16_t sourceLeft = left, sourceRight = right;
    if (c.channelMode == AudioChannelMode::Mono) left = right = static_cast<int16_t>((static_cast<int>(sourceLeft) + sourceRight) / 2);
    else if (c.channelMode == AudioChannelMode::LeftToBoth) right = left;
    else if (c.channelMode == AudioChannelMode::RightToBoth) left = right;
    else if (c.channelMode == AudioChannelMode::Swap) { left = sourceRight; right = sourceLeft; }
    bool clipped = false;
    const auto scale = [&](int16_t value, int percent) {
        const long v = c.muted ? 0 : std::lround(static_cast<double>(value) * masterGain * c.masterPercent * percent / 10'000.0);
        clipped = clipped || v < INT16_MIN || v > INT16_MAX;
        return static_cast<int16_t>(std::clamp(v, static_cast<long>(INT16_MIN), static_cast<long>(INT16_MAX)));
    };
    return {scale(left, c.leftPercent), scale(right, c.rightPercent), clipped};
}
