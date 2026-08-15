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

    const auto collapsedSize = CalculateAudioMixerSizePolicy(false, 96);
    REQUIRE(collapsedSize.minimumClient.cx == 720 && collapsedSize.minimumClient.cy == 440);
    const auto collapsed = CalculateAudioMixerLayout(false, 96, collapsedSize.minimumClient);
    REQUIRE(collapsed.meterRect.bottom <= collapsed.spectrumRect.top);
    REQUIRE(collapsed.connectionRect.bottom <= collapsed.inputRect.top);
    REQUIRE(collapsed.inputRect.bottom <= collapsed.outputRect.top);
    REQUIRE(collapsed.outputRect.bottom <= collapsed.meterRect.top);
    REQUIRE(collapsed.clipRect.bottom <= collapsed.meterRect.top);
    for(int i=0;i<3;++i){REQUIRE(collapsed.gainSliderRects[i].right<=collapsed.gainEditRects[i].left);REQUIRE(collapsed.gainPercentRects[i].right<=collapsed.muteRect.left);}
    REQUIRE(collapsed.spectrumRect.bottom <= collapsedSize.minimumClient.cy);
    REQUIRE(IsRectEmpty(&collapsed.diagnosticsRect));
    const auto expandedSize = CalculateAudioMixerSizePolicy(true, 144);
    REQUIRE(expandedSize.minimumClient.cx == 1080 && expandedSize.minimumClient.cy == 900);
    const auto expanded = CalculateAudioMixerLayout(true, 144, expandedSize.minimumClient);
    for(int i=0;i<3;++i){REQUIRE(expanded.gainSliderRects[i].right<=expanded.gainEditRects[i].left);REQUIRE(expanded.gainPercentRects[i].right<=expanded.muteRect.left);}
    REQUIRE(expanded.spectrumRect.bottom <= expanded.diagnosticsRect.top);
    REQUIRE(expanded.diagnosticsRect.bottom <= expandedSize.minimumClient.cy);
    const auto large = CalculateAudioMixerLayout(false, 96, {1000, 700});
    REQUIRE(large.spectrumRect.right - large.spectrumRect.left >
            collapsed.spectrumRect.right - collapsed.spectrumRect.left);
    REQUIRE(large.spectrumRect.bottom - large.spectrumRect.top >
            collapsed.spectrumRect.bottom - collapsed.spectrumRect.top);
    REQUIRE(IsAudioMixerDiagnosticsKey(WM_KEYDOWN, VK_TAB));
    REQUIRE(!IsAudioMixerDiagnosticsKey(WM_KEYUP, VK_TAB));
    REQUIRE(!IsAudioMixerDiagnosticsKey(WM_KEYDOWN, VK_RETURN));
    REQUIRE(ParseAudioGainPercent(L"0") == 0);
    REQUIRE(ParseAudioGainPercent(L"137") == 137);
    REQUIRE(ParseAudioGainPercent(L"250") == 200);
    REQUIRE(ParseAudioGainPercent(L"-5") == 0);
    REQUIRE(!ParseAudioGainPercent(L""));
    REQUIRE(!ParseAudioGainPercent(L"12x"));
    REQUIRE(AdjustAudioGainPercent(100, VK_UP) == 101);
    REQUIRE(AdjustAudioGainPercent(100, VK_DOWN) == 99);
    REQUIRE(AdjustAudioGainPercent(195, VK_NEXT) == 185);
    REQUIRE(AdjustAudioGainPercent(195, VK_PRIOR) == 200);
    REQUIRE(AudioMixerThemeActionLabel(AudioMixerTheme::Light) == L"어둡게");
    REQUIRE(AudioMixerThemeActionLabel(AudioMixerTheme::Dark) == L"밝게");
    REQUIRE(AudioMixerGainTrackbarPosition(137) == 137);
    REQUIRE(!ShouldRefreshEndpointName(7,7));
    REQUIRE(ShouldRefreshEndpointName(7,8));

    REQUIRE(PeakMagnitude(0) == 0);
    REQUIRE(PeakMagnitude(-1234) == 1234);
    REQUIRE(PeakMagnitude(1234) == 1234);
    REQUIRE(PeakMagnitude(INT16_MIN) == 32768);
    return 0;
}
