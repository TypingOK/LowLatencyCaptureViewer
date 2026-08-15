#include "audio/SpectrumAnalyzer.h"
#include <array>
#include <cstdlib>
int wmain(){SpectrumSampleTap tap;std::array<float,8> out{};tap.SetEnabled(false);int16_t s[]={1,3,5,7,9,11,13,15};tap.ObserveStereo(s,4);if(tap.TakeLatest(out)!=0)return 1;tap.SetEnabled(true);tap.ObserveStereo(s,4);if(tap.TakeLatest(out)!=1||out[0]<=0)return 1;return 0;}
