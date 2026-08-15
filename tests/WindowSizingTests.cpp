#include "ui/WindowSizing.h"

#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool value, const char* expression) {
    if (!value) {
        std::fprintf(stderr, "Requirement failed: %s\n", expression);
        std::abort();
    }
}
#define REQUIRE(expression) Require((expression), #expression)

void TestRelativeClientPreservesVideoAspectWithinBounds() {
    AppSettings settings{};
    settings.relativeWindowSize = true;
    settings.relativeWindowScalePpm = 500'000;
    const SIZE size = CalculateClientPixels(settings, kVideoPresets[0],
                                            SIZE{1920, 1080}, 0);
    REQUIRE(size.cx == 960);
    REQUIRE(size.cy == 540);
}

void TestPixelPerfectUsesNativeVideoSize() {
    AppSettings settings{};
    settings.pixelPerfect = true;
    const SIZE size = CalculateClientPixels(settings, kVideoPresets[1],
                                            SIZE{1920, 1080}, 0);
    REQUIRE(size.cx == 2560);
    REQUIRE(size.cy == 1440);
}

void TestInvalidMonitorFallsBackToNativeSize() {
    AppSettings settings{};
    settings.relativeWindowSize = true;
    const SIZE size = CalculateClientPixels(settings, kVideoPresets[2],
                                            SIZE{}, 500'000);
    REQUIRE(size.cx == 3840);
    REQUIRE(size.cy == 2160);
}

void TestZeroStoredScaleUsesFallbackAndMinimumBounds() {
    AppSettings settings{};
    settings.relativeWindowSize = true;
    settings.relativeWindowScalePpm = 0;
    const SIZE size = CalculateClientPixels(settings, kVideoPresets[0],
                                            SIZE{320, 200}, 250'000);
    REQUIRE(size.cx == 320);
    REQUIRE(size.cy == 180);
}
}

int wmain() {
    TestRelativeClientPreservesVideoAspectWithinBounds();
    TestPixelPerfectUsesNativeVideoSize();
    TestInvalidMonitorFallsBackToNativeSize();
    TestZeroStoredScaleUsesFallbackAndMinimumBounds();
    return 0;
}
