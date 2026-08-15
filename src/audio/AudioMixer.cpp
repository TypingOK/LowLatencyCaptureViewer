#include "audio/AudioMixer.h"

#include <algorithm>
#include <climits>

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
void MixStereoFrame(int16_t& left, int16_t& right, const AudioMixSnapshot& c) {
    const int16_t sourceLeft = left, sourceRight = right;
    if (c.channelMode == AudioChannelMode::Mono) left = right = static_cast<int16_t>((static_cast<int>(sourceLeft) + sourceRight) / 2);
    else if (c.channelMode == AudioChannelMode::LeftToBoth) right = left;
    else if (c.channelMode == AudioChannelMode::RightToBoth) left = right;
    else if (c.channelMode == AudioChannelMode::Swap) { left = sourceRight; right = sourceLeft; }
    const auto scale = [&](int16_t value, int percent) { const long v = c.muted ? 0 : static_cast<long>(value) * c.masterPercent * percent / 10000; return static_cast<int16_t>(std::clamp(v, static_cast<long>(INT16_MIN), static_cast<long>(INT16_MAX))); };
    left = scale(left, c.leftPercent); right = scale(right, c.rightPercent);
}
