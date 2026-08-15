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

    const auto collapsed = CalculateAudioMixerLayout(false, 96);
    REQUIRE(collapsed.clientSize.cx == 600 && collapsed.clientSize.cy == 330);
    REQUIRE(collapsed.meterRect.bottom <= collapsed.spectrumRect.top);
    REQUIRE(collapsed.spectrumRect.bottom <= collapsed.clientSize.cy);
    REQUIRE(IsRectEmpty(&collapsed.diagnosticsRect));
    const auto expanded = CalculateAudioMixerLayout(true, 144);
    REQUIRE(expanded.clientSize.cx == 900 && expanded.clientSize.cy == 765);
    REQUIRE(expanded.spectrumRect.bottom <= expanded.diagnosticsRect.top);
    REQUIRE(expanded.diagnosticsRect.bottom <= expanded.clientSize.cy);
    REQUIRE(IsAudioMixerDiagnosticsKey(WM_KEYDOWN, VK_TAB));
    REQUIRE(!IsAudioMixerDiagnosticsKey(WM_KEYUP, VK_TAB));
    REQUIRE(!IsAudioMixerDiagnosticsKey(WM_KEYDOWN, VK_RETURN));

    REQUIRE(PeakMagnitude(0) == 0);
    REQUIRE(PeakMagnitude(-1234) == 1234);
    REQUIRE(PeakMagnitude(1234) == 1234);
    REQUIRE(PeakMagnitude(INT16_MIN) == 32768);
    return 0;
}
