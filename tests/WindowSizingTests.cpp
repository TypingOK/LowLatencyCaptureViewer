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
}

int wmain() {
    TestRelativeClientPreservesVideoAspectWithinBounds();
    TestPixelPerfectUsesNativeVideoSize();
    return 0;
}
