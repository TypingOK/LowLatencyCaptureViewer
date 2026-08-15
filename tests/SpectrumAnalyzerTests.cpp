#include "audio/SpectrumAnalyzer.h"
#include <array>
#include <cstdlib>
#include <vector>
int wmain(){
    SpectrumSampleTap tap; std::array<float, SpectrumSampleTap::kCapacity> out{};
    tap.SetEnabled(false); int16_t s[]={1,3,5,7,9,11,13,15}; tap.ObserveStereo(s,4); if(tap.TakeLatest(out)!=0)return 1;
    tap.SetEnabled(true); if(tap.TakeLatest(out)!=0)return 2; tap.ObserveStereo(s,4); if(tap.TakeLatest(out)!=1||out[0]<=0)return 3;
    std::vector<int16_t> full(SpectrumSampleTap::kCapacity*4*2, 100); tap.ObserveStereo(full.data(), SpectrumSampleTap::kCapacity*4);
    if(tap.TakeLatest(out)!=out.size())return 4;
    tap.SetEnabled(false); tap.ObserveStereo(full.data(), SpectrumSampleTap::kCapacity*4); tap.SetEnabled(true); if(tap.TakeLatest(out)!=0)return 5;
    return 0;
}
