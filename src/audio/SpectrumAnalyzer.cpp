#include "audio/SpectrumAnalyzer.h"

#include <algorithm>
#include <cmath>
#include <complex>

float MapSpectrumMagnitudeForDisplay(float magnitude) noexcept {
    if(!(magnitude>0.0f))return 0.0f;
    const float db=20.0f*std::log10(magnitude);
    return std::clamp((db+72.0f)/72.0f,0.0f,1.0f);
}

void SpectrumSampleTap::SetEnabled(bool enabled) {
    uint64_t state=state_.load(std::memory_order_acquire);
    for (;;) {
        const bool currentlyEnabled=(state&kEnabledBit)!=0;
        if(currentlyEnabled==enabled)return;
        const uint64_t sequence=state&~kEnabledBit;
        const uint64_t desired=enabled?kEnabledBit|(sequence+kCapacity):sequence;
        if(enabled)readFloor_.store(sequence+kCapacity,std::memory_order_release);
        if(state_.compare_exchange_weak(state,desired,std::memory_order_acq_rel,std::memory_order_acquire))return;
    }
}

void SpectrumSampleTap::ObserveStereo(const int16_t* samples, size_t frames) {
    if (!samples || !(state_.load(std::memory_order_acquire)&kEnabledBit)) return;
    uint32_t phase = decimationPhase_.load(std::memory_order_relaxed);
    for (size_t frame = 0; frame < frames; ++frame) {
        if (phase == 0) {
            const int32_t mono = (static_cast<int32_t>(samples[frame * 2]) + samples[frame * 2 + 1]) / 2;
            uint64_t state=state_.load(std::memory_order_acquire);
            if(state&kEnabledBit) {
                const uint64_t sequence=state&~kEnabledBit;
                // Diagnostics must always yield to playback. A concurrent UI
                // state change loses this visualization sample instead of
                // retrying on the capture callback.
                if(state_.compare_exchange_strong(state,kEnabledBit|(sequence+1),
                        std::memory_order_acq_rel,std::memory_order_acquire)) {
                    const uint64_t packed=(((sequence+1)&0x0000FFFFFFFFFFFFull)<<16)|
                        static_cast<uint16_t>(static_cast<int16_t>(mono));
                    slots_[sequence%kCapacity].store(packed,std::memory_order_release);
                }
            }
        }
        phase = (phase + 1) % 4;
    }
    decimationPhase_.store(phase, std::memory_order_relaxed);
}

size_t SpectrumSampleTap::TakeLatest(std::span<float> out) const {
    const uint64_t capturedState=state_.load(std::memory_order_acquire);
    if (!(capturedState&kEnabledBit)) return 0;
    const uint64_t end=capturedState&~kEnabledBit;
    const uint64_t floor = readFloor_.load(std::memory_order_acquire);
    const uint64_t available = end > floor ? end - floor : 0;
    const size_t count = (std::min)(out.size(), static_cast<size_t>((std::min)(available, static_cast<uint64_t>(kCapacity))));
    const uint64_t start = end - count;
    for (size_t i = 0; i < count; ++i) {
        const uint64_t sequence = start + i;
        const size_t slot = sequence % kCapacity;
        const uint64_t packed = slots_[slot].load(std::memory_order_acquire);
        if ((packed >> 16) != ((sequence + 1) & 0x0000FFFFFFFFFFFFull)) return 0;
        const int16_t sample = static_cast<int16_t>(packed & 0xffffu);
        out[i] = sample / 32768.0f;
    }
    return state_.load(std::memory_order_acquire)==capturedState ? count : 0;
}

std::array<float, kSpectrumBarCount> CalculateSpectrumBars(std::span<const float> samples, int sampleRate) {
    constexpr size_t n = 1024; constexpr float pi = 3.14159265358979323846f;
    static const auto hann = [] { std::array<float,n> value{}; for(size_t i=0;i<n;++i)value[i]=0.5f-0.5f*std::cos(2.0f*pi*i/static_cast<float>(n-1)); return value; }();
    static const auto stageSteps = [] { std::array<std::complex<float>,10> value{}; size_t stage=0; for(size_t len=2;len<=n;len<<=1)value[stage++]=std::polar(1.0f,-2.0f*pi/static_cast<float>(len)); return value; }();
    static const auto bandEdges = [] { std::array<float,kSpectrumBarCount+1> value{}; for(size_t band=0;band<value.size();++band)value[band]=40.0f*std::pow(150.0f,static_cast<float>(band)/kSpectrumBarCount); return value; }();
    std::array<float, kSpectrumBarCount> bars{};
    if (samples.empty() || sampleRate <= 0) return bars;
    std::array<std::complex<float>, n> fft{};
    const size_t copied = (std::min)(samples.size(), n);
    const size_t offset = samples.size() - copied;
    for (size_t i = 0; i < copied; ++i) {
        fft[n - copied + i] = samples[offset + i] * hann[i];
    }
    for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(fft[i], fft[j]); }
    size_t stage=0; for (size_t len = 2; len <= n; len <<= 1,++stage) { const std::complex<float> step = stageSteps[stage]; for (size_t base = 0; base < n; base += len) { std::complex<float> w{1,0}; for (size_t i = 0; i < len / 2; ++i) { const auto u=fft[base+i],v=fft[base+i+len/2]*w; fft[base+i]=u+v; fft[base+i+len/2]=u-v; w*=step; } } }
    for (size_t band = 0; band < bars.size(); ++band) {
        const float low = bandEdges[band]; const float high = bandEdges[band+1];
        const size_t first = (std::max)(size_t{1}, static_cast<size_t>(std::ceil(low * n / sampleRate)));
        const size_t last = (std::min)(n / 2, static_cast<size_t>(std::floor(high * n / sampleRate)));
        float energy = 0; size_t bins = 0; for (size_t bin = first; bin <= last; ++bin) { energy += std::abs(fft[bin]); ++bins; }
        const float magnitude=bins ? energy*4.0f/(static_cast<float>(n)*bins):0.0f;
        bars[band]=MapSpectrumMagnitudeForDisplay(magnitude);
    }
    return bars;
}
