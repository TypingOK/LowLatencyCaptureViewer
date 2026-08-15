#include "video/OutputLayout.h"

#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool value, const char* expression) {
    if (!value) { std::fprintf(stderr, "Requirement failed: %s\n", expression); std::abort(); }
}
#define REQUIRE(expression) Require((expression), #expression)

void TestIntegerScaleCentersWithinOutput() {
    const VideoOutputLayout layout = CalculatePixelPerfectLayout(1920, 1080, 3840, 2160);
    REQUIRE(layout.video.left == 0); REQUIRE(layout.video.top == 0);
    REQUIRE(layout.video.right == 3840); REQUIRE(layout.video.bottom == 2160);
    REQUIRE(!layout.hasBorders);
}

void TestIntegerScaleLeavesBlackBorders() {
    const VideoOutputLayout layout = CalculatePixelPerfectLayout(1920, 1080, 2560, 1440);
    REQUIRE(layout.video.left == 320); REQUIRE(layout.video.top == 180);
    REQUIRE(layout.video.right == 2240); REQUIRE(layout.video.bottom == 1260);
    REQUIRE(layout.hasBorders);
}

void TestOversizedInputFitsWithoutCrop() {
    const VideoOutputLayout layout = CalculatePixelPerfectLayout(3840, 2160, 1920, 1200);
    REQUIRE(layout.video.left == 0); REQUIRE(layout.video.top == 60);
    REQUIRE(layout.video.right == 1920); REQUIRE(layout.video.bottom == 1140);
    REQUIRE(layout.hasBorders);
}
}

int wmain() {
    TestIntegerScaleCentersWithinOutput();
    TestIntegerScaleLeavesBlackBorders();
    TestOversizedInputFitsWithoutCrop();
    return 0;
}
