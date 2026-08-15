#include "audio/DriftResampler.h"
#include "audio/PcmRingBuffer.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool ok, const char* expression) { if (!ok) { std::fprintf(stderr, "Requirement failed: %s\n", expression); std::abort(); } }
#define REQUIRE(expression) Require((expression), #expression)
}

int wmain() {
    std::atomic<UINT32> frames{0}; std::atomic<uint64_t> overrunFrames{0}; std::atomic<uint64_t> lastOverrun{0};
    PcmRingBuffer ring(4, 2, frames, overrunFrames, lastOverrun);
    const std::array<int16_t, 12> input{1, 11, 2, 12, 3, 13, 4, 14, 5, 15, 6, 16};
    ring.Push(input.data(), 6, true, 123);
    REQUIRE(ring.AvailableFrames() == 4); REQUIRE(overrunFrames.load() == 2);
    std::array<int16_t, 8> output{}; REQUIRE(ring.Pop(output.data(), 4) == 4);
    REQUIRE((output == std::array<int16_t, 8>{3,13,4,14,5,15,6,16}));
    ring.Clear(); REQUIRE(ring.AvailableFrames() == 0);
    return 0;
}
