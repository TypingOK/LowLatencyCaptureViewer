#pragma once

#include <atomic>
#include <cstdint>

// Staged owner for the counters shared by capture, rendering, and OSD.
// The next composition phase removes the remaining main.cpp aliases.
struct RuntimeStats {
    std::atomic<uint64_t> videoCapturedFrames{0};
    std::atomic<uint64_t> videoPresentedFrames{0};
    std::atomic<uint64_t> videoReplacedFrames{0};
    std::atomic<int64_t> videoAppLatencyUs{-1};
    std::atomic<uint64_t> overlayGeneration{1};
    std::atomic<uint64_t> overlayRenderedFrames{0};
    std::atomic<double> osdInputFps{0.0};
    std::atomic<double> osdPresentFps{0.0};
};
