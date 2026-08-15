#include "audio/AudioMeterState.h"
#include "ui/AudioMixerUiPolicy.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Require(bool condition, const char* expression) {
    if (!condition) {
        std::fprintf(stderr, "Requirement failed: %s\n", expression);
        std::abort();
    }
}

#define REQUIRE(expression) Require((expression), #expression)

}  // namespace

int wmain() {
    REQUIRE(ShouldShowAudioOnlyHelp(RunMode::AudioOnly, 0, 1));
    REQUIRE(!ShouldShowAudioOnlyHelp(RunMode::VideoAndAudio, 0, 1));
    REQUIRE(!ShouldShowAudioOnlyHelp(RunMode::AudioOnly, 1, 1));
    REQUIRE(SpectrumEnabledForWindowState(false));
    REQUIRE(!SpectrumEnabledForWindowState(true));

    REQUIRE(PeakMagnitude(0) == 0);
    REQUIRE(PeakMagnitude(-1234) == 1234);
    REQUIRE(PeakMagnitude(1234) == 1234);
    REQUIRE(PeakMagnitude(INT16_MIN) == 32768);
    return 0;
}
