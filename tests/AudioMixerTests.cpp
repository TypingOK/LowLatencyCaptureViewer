#include "audio/AudioMixer.h"
#include "audio/AudioMeterState.h"
#include <cstdlib>
void Require(bool value) { if (!value) std::abort(); }
int wmain() {
    const auto stereo = MixStereoFrame(1000, -2000, {}, 1.0);
    Require(stereo.left == 1000 && stereo.right == -2000 && !stereo.clipped);
    Require(MixStereoFrame(1000, 3000, {100,100,100,AudioChannelMode::Mono,false}, 1.0).left == 2000);
    Require(MixStereoFrame(1000, 3000, {100,100,100,AudioChannelMode::LeftToBoth,false}, 1.0).right == 1000);
    Require(MixStereoFrame(1000, 3000, {100,100,100,AudioChannelMode::RightToBoth,false}, 1.0).left == 3000);
    Require(MixStereoFrame(1000, 3000, {100,100,100,AudioChannelMode::Swap,false}, 1.0).left == 3000);
    const auto muted = MixStereoFrame(1000, 3000, {100,100,100,AudioChannelMode::Stereo,true}, 1.0);
    Require(muted.left == 0 && muted.right == 0);
    const auto gains = MixStereoFrame(1000, 2000, {100,200,50,AudioChannelMode::Stereo,false}, 1.0);
    Require(gains.left == 2000 && gains.right == 1000);
    const auto clipped = MixStereoFrame(30000, -30000, {100,200,200,AudioChannelMode::Stereo,false}, 1.0);
    Require(clipped.left == 32767 && clipped.right == -32768 && clipped.clipped);
    Require(!RequiresChannelMix({}));
    Require(RequiresChannelMix({100,200,100,AudioChannelMode::Stereo,false}));
    const auto masterOnly = MixStereoFrame(20000, -20000, {200,100,100,AudioChannelMode::Stereo,false}, 2.0);
    Require(masterOnly.left == 32767 && masterOnly.right == -32768 && masterOnly.clipped);
    const int16_t asymmetric[] = {100, -900, -1200, 300, INT16_MIN, 7};
    const auto peaks = MeasureStereoPeaks(asymmetric, 3, true);
    Require(peaks.left == 32768 && peaks.right == 900);
    const auto disabled = MeasureStereoPeaks(asymmetric, 3, false);
    Require(disabled.left == 0 && disabled.right == 0);
    return 0;
}
