#include "audio/SpectrumAnalyzer.h"
#include <algorithm>
#include <cmath>
void SpectrumSampleTap::ObserveStereo(const int16_t* samples, size_t frames) {
    if (!enabled_.load(std::memory_order_relaxed) || !samples) return;
    uint64_t sequence = writeSequence_.load(std::memory_order_relaxed);
    for (size_t frame=0; frame<frames; frame+=4) {
        const int32_t mono=(static_cast<int32_t>(samples[frame*2])+samples[frame*2+1])/2;
        samples_[sequence % kCapacity].store(static_cast<int16_t>(mono), std::memory_order_relaxed);
        ++sequence;
    }
    writeSequence_.store(sequence, std::memory_order_release);
}
size_t SpectrumSampleTap::TakeLatest(std::span<float> out) const {
    const uint64_t end=writeSequence_.load(std::memory_order_acquire); const size_t count=(std::min)(out.size(), static_cast<size_t>((std::min)(end, static_cast<uint64_t>(kCapacity))));
    const uint64_t start=end-count; for(size_t i=0;i<count;++i) out[i]=samples_[(start+i)%kCapacity].load(std::memory_order_relaxed)/32768.0f; return count;
}
std::array<float,kSpectrumBarCount> CalculateSpectrumBars(std::span<const float> samples,int sampleRate) {
    std::array<float,kSpectrumBarCount> bars{}; if(samples.empty()||sampleRate<=0)return bars;
    constexpr float pi=3.14159265358979323846f;
    for(size_t band=0;band<bars.size();++band){const float low=40.0f*std::pow(6000.0f/40.0f,static_cast<float>(band)/bars.size());const float high=40.0f*std::pow(6000.0f/40.0f,static_cast<float>(band+1)/bars.size());const float hz=std::sqrt(low*high);float re=0,im=0;for(size_t i=0;i<samples.size();++i){const float phase=2*pi*hz*i/sampleRate;re+=samples[i]*std::cos(phase);im-=samples[i]*std::sin(phase);}bars[band]=(std::min)(1.0f,std::sqrt(re*re+im*im)*2.0f/static_cast<float>(samples.size()));}return bars;
}
