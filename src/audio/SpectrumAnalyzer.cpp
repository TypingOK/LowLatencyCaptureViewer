#include "audio/SpectrumAnalyzer.h"

#include <algorithm>
#include <cmath>
#include <complex>

void SpectrumSampleTap::SetEnabled(bool enabled) {
    if (enabled) {
        if (enabled_.load(std::memory_order_acquire)) return;
        readFloor_.store(writeSequence_.load(std::memory_order_acquire), std::memory_order_relaxed);
        enabled_.store(true, std::memory_order_release);
    } else {
        enabled_.store(false, std::memory_order_release);
    }
}

void SpectrumSampleTap::ObserveStereo(const int16_t* samples, size_t frames) {
    if (!enabled_.load(std::memory_order_acquire) || !samples) return;
    uint64_t sequence = writeSequence_.load(std::memory_order_relaxed);
    uint32_t phase = decimationPhase_.load(std::memory_order_relaxed);
    for (size_t frame = 0; frame < frames; ++frame) {
        if (phase == 0) {
            const int32_t mono = (static_cast<int32_t>(samples[frame * 2]) + samples[frame * 2 + 1]) / 2;
            const size_t slot = sequence % kCapacity;
            stamps_[slot].store(sequence * 2 + 1, std::memory_order_release);
            samples_[slot].store(static_cast<int16_t>(mono), std::memory_order_relaxed);
            stamps_[slot].store(sequence * 2 + 2, std::memory_order_release);
            ++sequence;
            writeSequence_.store(sequence, std::memory_order_release);
        }
        phase = (phase + 1) % 4;
    }
    decimationPhase_.store(phase, std::memory_order_relaxed);
    writeSequence_.store(sequence, std::memory_order_release);
}

size_t SpectrumSampleTap::TakeLatest(std::span<float> out) const {
    if (!enabled_.load(std::memory_order_acquire)) return 0;
    const uint64_t end = writeSequence_.load(std::memory_order_acquire);
    const uint64_t floor = readFloor_.load(std::memory_order_acquire);
    const uint64_t available = end > floor ? end - floor : 0;
    const size_t count = (std::min)(out.size(), static_cast<size_t>((std::min)(available, static_cast<uint64_t>(kCapacity))));
    const uint64_t start = end - count;
    for (size_t i = 0; i < count; ++i) {
        const uint64_t sequence = start + i;
        const size_t slot = sequence % kCapacity;
        const uint64_t expected = sequence * 2 + 2;
        if (stamps_[slot].load(std::memory_order_acquire) != expected) return 0;
        const int16_t sample = samples_[slot].load(std::memory_order_relaxed);
        if (stamps_[slot].load(std::memory_order_acquire) != expected) return 0;
        out[i] = sample / 32768.0f;
    }
    const uint64_t after = writeSequence_.load(std::memory_order_acquire);
    return after == end ? count : 0;
}

std::array<float, kSpectrumBarCount> CalculateSpectrumBars(std::span<const float> samples, int sampleRate) {
    constexpr size_t n = 1024; constexpr float pi = 3.14159265358979323846f;
    std::array<float, kSpectrumBarCount> bars{};
    if (samples.empty() || sampleRate <= 0) return bars;
    std::array<std::complex<float>, n> fft{};
    const size_t copied = (std::min)(samples.size(), n);
    const size_t offset = samples.size() - copied;
    for (size_t i = 0; i < copied; ++i) {
        const float window = 0.5f - 0.5f * std::cos(2.0f * pi * i / static_cast<float>(n - 1));
        fft[n - copied + i] = samples[offset + i] * window;
    }
    for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(fft[i], fft[j]); }
    for (size_t len = 2; len <= n; len <<= 1) { const std::complex<float> step = std::polar(1.0f, -2.0f * pi / static_cast<float>(len)); for (size_t base = 0; base < n; base += len) { std::complex<float> w{1,0}; for (size_t i = 0; i < len / 2; ++i) { const auto u=fft[base+i],v=fft[base+i+len/2]*w; fft[base+i]=u+v; fft[base+i+len/2]=u-v; w*=step; } } }
    for (size_t band = 0; band < bars.size(); ++band) {
        const float low = 40.0f * std::pow(150.0f, static_cast<float>(band) / bars.size());
        const float high = 40.0f * std::pow(150.0f, static_cast<float>(band + 1) / bars.size());
        const size_t first = (std::max)(size_t{1}, static_cast<size_t>(std::ceil(low * n / sampleRate)));
        const size_t last = (std::min)(n / 2, static_cast<size_t>(std::floor(high * n / sampleRate)));
        float energy = 0; size_t bins = 0; for (size_t bin = first; bin <= last; ++bin) { energy += std::abs(fft[bin]); ++bins; }
        bars[band] = bins ? (std::min)(1.0f, energy * 4.0f / (static_cast<float>(n) * bins)) : 0.0f;
    }
    return bars;
}
