#include "audio/AudioMixer.h"
#include <cstdio>
#include <cstdlib>
void Require(bool value) { if (!value) std::abort(); }
int wmain() { int16_t l=1000,r=2000; MixStereoFrame(l,r,{100,200,50,AudioChannelMode::Swap,false}); Require(l==4000 && r==500); MixStereoFrame(l,r,{100,100,100,AudioChannelMode::Stereo,true}); Require(l==0 && r==0); return 0; }
