#include "audio/DriftResampler.h"
#include "audio/AudioEndpointEnumerator.h"
#include "audio/CaptureAudioFormat.h"
#include "audio/PcmRingBuffer.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

namespace {
void Require(bool condition, const char* expression) {
    if (!condition) {
        std::fprintf(stderr, "Requirement failed: %s\n", expression);
        std::abort();
    }
}
#define REQUIRE(expression) Require((expression), #expression)

struct RingStats {
    std::atomic<UINT32> available{0};
    std::atomic<uint64_t> overrunFrames{0};
    std::atomic<uint64_t> lastOverrunMs{0};
};

void TestPartialPopPreservesStereoFifoOrder() {
    RingStats stats;
    PcmRingBuffer ring(4, stats.available, stats.overrunFrames, stats.lastOverrunMs);
    const std::array<int16_t, 6> input{1, 11, 2, 12, 3, 13};
    std::array<int16_t, 4> first{};
    std::array<int16_t, 2> second{};
    ring.Push(input.data(), 3, true, 10);
    REQUIRE(ring.Pop(first.data(), 2) == 2);
    REQUIRE((first == std::array<int16_t, 4>{1, 11, 2, 12}));
    REQUIRE(ring.AvailableFrames() == 1);
    REQUIRE(ring.Pop(second.data(), 1) == 1);
    REQUIRE((second == std::array<int16_t, 2>{3, 13}));
}

void TestNormalOverflowDropsOldestFramesAndTracksLoss() {
    RingStats stats;
    PcmRingBuffer ring(4, stats.available, stats.overrunFrames, stats.lastOverrunMs);
    const std::array<int16_t, 8> initial{1, 11, 2, 12, 3, 13, 4, 14};
    const std::array<int16_t, 4> incoming{5, 15, 6, 16};
    std::array<int16_t, 8> output{};
    ring.Push(initial.data(), 4, true, 10);
    ring.Push(incoming.data(), 2, true, 123);
    REQUIRE(ring.Pop(output.data(), 4) == 4);
    REQUIRE((output == std::array<int16_t, 8>{3, 13, 4, 14, 5, 15, 6, 16}));
    REQUIRE(stats.overrunFrames.load() == 2);
    REQUIRE(stats.lastOverrunMs.load() == 123);
    REQUIRE(ring.Overruns() == 1);
}

void TestFullPacketReplacesQueuedFramesAndCountsAllLoss() {
    RingStats stats;
    PcmRingBuffer ring(4, stats.available, stats.overrunFrames, stats.lastOverrunMs);
    const std::array<int16_t, 6> queued{1, 11, 2, 12, 3, 13};
    const std::array<int16_t, 8> incoming{4, 14, 5, 15, 6, 16, 7, 17};
    std::array<int16_t, 8> output{};
    ring.Push(queued.data(), 3, true, 10);
    ring.Push(incoming.data(), 4, true, 456);
    REQUIRE(ring.Pop(output.data(), 4) == 4);
    REQUIRE(output == incoming);
    REQUIRE(stats.overrunFrames.load() == 3);
    REQUIRE(stats.lastOverrunMs.load() == 456);
    REQUIRE(ring.Overruns() == 1);
}

void TestOversizedPacketKeepsNewestFrames() {
    RingStats stats;
    PcmRingBuffer ring(4, stats.available, stats.overrunFrames, stats.lastOverrunMs);
    const std::array<int16_t, 12> input{1, 11, 2, 12, 3, 13, 4, 14, 5, 15, 6, 16};
    std::array<int16_t, 8> output{};
    ring.Push(input.data(), 6, true, 789);
    REQUIRE(ring.Pop(output.data(), 4) == 4);
    REQUIRE((output == std::array<int16_t, 8>{3, 13, 4, 14, 5, 15, 6, 16}));
    REQUIRE(stats.overrunFrames.load() == 2);
    REQUIRE(stats.lastOverrunMs.load() == 789);
}

void TestUntrackedOverflowDoesNotChangeDiagnostics() {
    RingStats stats;
    PcmRingBuffer ring(4, stats.available, stats.overrunFrames, stats.lastOverrunMs);
    const std::array<int16_t, 10> input{1, 11, 2, 12, 3, 13, 4, 14, 5, 15};
    ring.Push(input.data(), 5, false, 999);
    REQUIRE(stats.overrunFrames.load() == 0);
    REQUIRE(stats.lastOverrunMs.load() == 0);
    REQUIRE(ring.Overruns() == 0);
}

void TestCompatible24BitMonoWritesStereoWithoutScratchBuffer() {
    RingStats stats;
    PcmRingBuffer ring(4, stats.available, stats.overrunFrames, stats.lastOverrunMs);
    const std::array<BYTE, 6> source{0x00, 0x00, 0x80, 0x00, 0x00, 0x40};
    const CaptureAudioFormat format{CaptureAudioEncoding::PcmInteger,
                                    CaptureAudioPath::Convert, 24, 24, 1, 3};
    std::array<int16_t, 4> output{};
    ring.PushConverted(source.data(), 2, format, false, 0);
    REQUIRE(ring.Pop(output.data(), 2) == 2);
    REQUIRE((output == std::array<int16_t, 4>{-32768, -32768, 16384, 16384}));
}

void TestCompatible32BitMonoWritesStereoWithoutScratchBuffer() {
    RingStats stats;
    PcmRingBuffer ring(4, stats.available, stats.overrunFrames, stats.lastOverrunMs);
    const std::array<BYTE, 8> source{0x00, 0x00, 0x00, 0x80,
                                     0x00, 0x00, 0x00, 0x40};
    const CaptureAudioFormat format{CaptureAudioEncoding::PcmInteger,
                                    CaptureAudioPath::Convert, 32, 32, 1, 4};
    std::array<int16_t, 4> output{};
    ring.PushConverted(source.data(), 2, format, false, 0);
    REQUIRE(ring.Pop(output.data(), 2) == 2);
    REQUIRE((output == std::array<int16_t, 4>{-32768, -32768, 16384, 16384}));
}

void TestCompatibleFloatStereoClampsToInt16Endpoints() {
    RingStats stats;
    PcmRingBuffer ring(4, stats.available, stats.overrunFrames, stats.lastOverrunMs);
    const std::array<float, 2> source{1.5f, -1.25f};
    const CaptureAudioFormat format{CaptureAudioEncoding::Float,
                                    CaptureAudioPath::Convert, 32, 32, 2, 8};
    std::array<int16_t, 2> output{};
    ring.PushConverted(reinterpret_cast<const BYTE*>(source.data()), 1, format,
                       false, 0);
    REQUIRE(ring.Pop(output.data(), 1) == 1);
    REQUIRE((output == std::array<int16_t, 2>{32767, -32768}));
}

void TestCompatibleFloatTreatsNonFiniteSamplesAsSilence() {
    RingStats stats;
    PcmRingBuffer ring(4, stats.available, stats.overrunFrames, stats.lastOverrunMs);
    const std::array<float, 2> source{std::numeric_limits<float>::quiet_NaN(),
                                      std::numeric_limits<float>::infinity()};
    const CaptureAudioFormat format{CaptureAudioEncoding::Float,
                                    CaptureAudioPath::Convert, 32, 32, 2, 8};
    std::array<int16_t, 2> output{};
    ring.PushConverted(reinterpret_cast<const BYTE*>(source.data()), 1, format,
                       false, 0);
    REQUIRE(ring.Pop(output.data(), 1) == 1);
    REQUIRE((output == std::array<int16_t, 2>{0, 0}));
}

std::vector<int16_t> RenderAtRatio(double ratio, size_t& produced) {
    RingStats stats;
    PcmRingBuffer ring(256, stats.available, stats.overrunFrames, stats.lastOverrunMs);
    std::vector<int16_t> input(128 * 2);
    for (size_t frame = 0; frame < 128; ++frame) {
        input[frame * 2] = static_cast<int16_t>(-5000 + frame * 50);
        input[frame * 2 + 1] = static_cast<int16_t>(5000 - frame * 40);
    }
    ring.Push(input.data(), 128, false, 0);
    std::atomic<UINT32> buffered{0};
    DriftResampler resampler(ring, buffered);
    std::vector<int16_t> output(32 * 2);
    produced = resampler.Render(output.data(), 32, ratio);
    output.resize(produced * 2);
    return output;
}

void TestResamplerClampsRatioAndProducesBoundedStereo() {
    size_t lowProduced = 0, minProduced = 0, highProduced = 0, maxProduced = 0;
    const auto belowMinimum = RenderAtRatio(0.5, lowProduced);
    const auto minimum = RenderAtRatio(0.999, minProduced);
    const auto aboveMaximum = RenderAtRatio(2.0, highProduced);
    const auto maximum = RenderAtRatio(1.001, maxProduced);
    REQUIRE(lowProduced <= 32);
    REQUIRE(highProduced <= 32);
    REQUIRE(lowProduced == minProduced);
    REQUIRE(highProduced == maxProduced);
    REQUIRE(belowMinimum == minimum);
    REQUIRE(aboveMaximum == maximum);
    REQUIRE(!minimum.empty());
    for (size_t frame = 0; frame < minProduced; ++frame) {
        REQUIRE(minimum[frame * 2] >= -5000 && minimum[frame * 2] <= 1350);
        REQUIRE(minimum[frame * 2 + 1] >= -80 && minimum[frame * 2 + 1] <= 5000);
    }
}

void TestResamplerResetClearsBufferedState() {
    RingStats stats;
    PcmRingBuffer ring(128, stats.available, stats.overrunFrames, stats.lastOverrunMs);
    std::array<int16_t, 128> input{};
    for (size_t frame = 0; frame < 64; ++frame) {
        input[frame * 2] = static_cast<int16_t>(frame * 10);
        input[frame * 2 + 1] = static_cast<int16_t>(-static_cast<int>(frame * 10));
    }
    ring.Push(input.data(), 64, false, 0);
    std::atomic<UINT32> buffered{0};
    DriftResampler resampler(ring, buffered);
    std::array<int16_t, 16> output{};
    REQUIRE(resampler.Render(output.data(), 8, 1.0) <= 8);
    REQUIRE(resampler.BufferedFrames() > 0);
    resampler.Reset();
    REQUIRE(resampler.BufferedFrames() == 0);
    REQUIRE(buffered.load() == 0);
}

void TestSharedPeriodSelectionClampsToSupportedMultiples() {
    AudioClient3Support support{};
    support.supported = true;
    support.fundamentalFrames = 48;
    support.minimumFrames = 96;
    support.maximumFrames = 480;
    REQUIRE(ClosestSupportedSharedPeriod(10, support) == 96);
    REQUIRE(ClosestSupportedSharedPeriod(250, support) == 240);
    REQUIRE(ClosestSupportedSharedPeriod(999, support) == 480);
}
}  // namespace

int wmain() {
    TestPartialPopPreservesStereoFifoOrder();
    TestNormalOverflowDropsOldestFramesAndTracksLoss();
    TestFullPacketReplacesQueuedFramesAndCountsAllLoss();
    TestOversizedPacketKeepsNewestFrames();
    TestUntrackedOverflowDoesNotChangeDiagnostics();
    TestCompatible24BitMonoWritesStereoWithoutScratchBuffer();
    TestCompatible32BitMonoWritesStereoWithoutScratchBuffer();
    TestCompatibleFloatStereoClampsToInt16Endpoints();
    TestCompatibleFloatTreatsNonFiniteSamplesAsSilence();
    TestResamplerClampsRatioAndProducesBoundedStereo();
    TestResamplerResetClearsBufferedState();
    TestSharedPeriodSelectionClampsToSupportedMultiples();
    return 0;
}
