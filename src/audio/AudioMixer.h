#pragma once

#include "app/AppTypes.h"

#include <atomic>
#include <cstdint>

struct AudioMixSnapshot {
    int masterPercent = 100;
    int leftPercent = 100;
    int rightPercent = 100;
    AudioChannelMode channelMode = AudioChannelMode::Stereo;
    bool muted = false;
};

class AudioMixControls {
public:
    void Set(AudioMixSnapshot snapshot);
    AudioMixSnapshot Load() const;
private:
    std::atomic<int> master_{100}, left_{100}, right_{100};
    std::atomic<AudioChannelMode> mode_{AudioChannelMode::Stereo};
    std::atomic<bool> muted_{false};
};

struct AudioMixFrameResult { int16_t left; int16_t right; bool clipped; };
bool RequiresChannelMix(const AudioMixSnapshot& controls) noexcept;
AudioMixFrameResult MixStereoFrame(int16_t left, int16_t right,
                                   const AudioMixSnapshot& controls,
                                   double masterGain) noexcept;
