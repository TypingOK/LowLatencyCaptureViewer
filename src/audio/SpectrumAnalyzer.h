#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
class SpectrumSampleTap {
public:
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    static constexpr size_t kCapacity = 2048;
    void SetEnabled(bool enabled);
    void ObserveStereo(const int16_t* samples, size_t frames);
    size_t TakeLatest(std::span<float> monoOutput) const;
private:
    // Low 16 bits hold the PCM sample and the upper 48 bits identify the
    // exact write. Publishing both in one atomic prevents torn windows.
    std::array<std::atomic<uint64_t>, kCapacity> slots_{};
    static constexpr uint64_t kEnabledBit = uint64_t{1} << 63;
    std::atomic<uint64_t> state_{kEnabledBit};
    std::atomic<uint64_t> readFloor_{0};
    std::atomic<uint32_t> decimationPhase_{0};
};
inline constexpr size_t kSpectrumBarCount = 24;
float MapSpectrumMagnitudeForDisplay(float magnitude) noexcept;
std::array<float, kSpectrumBarCount> CalculateSpectrumBars(std::span<const float> samples, int sampleRate);
