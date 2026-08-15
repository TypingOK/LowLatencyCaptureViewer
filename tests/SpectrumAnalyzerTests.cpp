#include "audio/SpectrumAnalyzer.h"
#include <array>
#include <algorithm>
#include <cstdlib>
#include <vector>
#include <cmath>
int wmain(){
    if(MapSpectrumMagnitudeForDisplay(0.0f)!=0.0f)return 20;
    if(MapSpectrumMagnitudeForDisplay(0.0001f)!=0.0f)return 21;
    const float quiet=MapSpectrumMagnitudeForDisplay(0.001f),normal=MapSpectrumMagnitudeForDisplay(0.1f);
    if(!(quiet>0.0f&&quiet<normal&&normal<1.0f))return 22;
    if(MapSpectrumMagnitudeForDisplay(1.0f)!=1.0f)return 23;
    SpectrumSampleTap tap; std::array<float, SpectrumSampleTap::kCapacity> out{};
    tap.SetEnabled(false); int16_t s[]={1,3,5,7,9,11,13,15}; tap.ObserveStereo(s,4); if(tap.TakeLatest(out)!=0)return 1;
    tap.SetEnabled(true); if(tap.TakeLatest(out)!=0)return 2; tap.ObserveStereo(s,4); if(tap.TakeLatest(out)!=1||out[0]<=0)return 3;
    std::vector<int16_t> full(SpectrumSampleTap::kCapacity*4*2, 100); tap.ObserveStereo(full.data(), SpectrumSampleTap::kCapacity*4);
    if(tap.TakeLatest(out)!=out.size())return 4;
    tap.SetEnabled(false); tap.ObserveStereo(full.data(), SpectrumSampleTap::kCapacity*4); tap.SetEnabled(true); if(tap.TakeLatest(out)!=0)return 5;
    constexpr int rate=12000; constexpr size_t n=1024; constexpr float pi=3.14159265358979323846f;
    std::array<float,n> silence{}; auto zero=CalculateSpectrumBars(silence,rate); for(float v:zero)if(v!=0)return 6;
    std::array<float,n> quietTone{};for(size_t i=0;i<n;++i)quietTone[i]=0.01f*std::sin(2*pi*1000.0f*i/rate);const auto quietBars=CalculateSpectrumBars(quietTone,rate);if(std::none_of(quietBars.begin(),quietBars.end(),[](float v){return v>0.0f;}))return 24;
    size_t previous=0;
    for(float frequency : {100.0f,1000.0f,5000.0f}) { std::array<float,n> tone{}; for(size_t i=0;i<n;++i)tone[i]=0.8f*std::sin(2*pi*frequency*i/rate); const auto bars=CalculateSpectrumBars(tone,rate); const size_t peak=static_cast<size_t>(std::max_element(bars.begin(),bars.end())-bars.begin()); if(frequency>100&&peak<=previous)return 7; previous=peak; for(float v:bars)if(v<0||v>1)return 8; }
    return 0;
}
