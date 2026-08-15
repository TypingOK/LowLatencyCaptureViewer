#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
class SpectrumSampleTap {
public:
    static constexpr size_t kCapacity = 2048;
    void SetEnabled(bool enabled);
    void ObserveStereo(const int16_t* samples, size_t frames);
    size_t TakeLatest(std::span<float> monoOutput) const;
private:
    std::array<std::atomic<int16_t>, kCapacity> samples_{};
    std::array<std::atomic<uint64_t>, kCapacity> stamps_{};
    std::atomic<uint64_t> writeSequence_{0};
    std::atomic<uint64_t> readFloor_{0};
    std::atomic<uint32_t> decimationPhase_{0};
    std::atomic<bool> enabled_{true};
};
inline constexpr size_t kSpectrumBarCount = 24;
std::array<float, kSpectrumBarCount> CalculateSpectrumBars(std::span<const float> samples, int sampleRate);
