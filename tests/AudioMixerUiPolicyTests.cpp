#include "audio/AudioMeterState.h"
#include "ui/AudioMixerUiPolicy.h"

#include <cstdio>
#include <cstdlib>
#include <cmath>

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

    const auto collapsedSize = CalculateAudioMixerSizePolicy(false, 96);
    REQUIRE(collapsedSize.minimumClient.cx == 720 && collapsedSize.minimumClient.cy == 340);
    const auto collapsed = CalculateAudioMixerLayout(false, 96, collapsedSize.minimumClient);
    REQUIRE(collapsed.connectionRect.bottom <= collapsed.inputRect.top);
    REQUIRE(collapsed.inputRect.bottom <= collapsed.outputRect.top);
    REQUIRE(collapsed.outputRect.bottom <= collapsed.leftPeakRect.top);
    REQUIRE(collapsed.clipRect.bottom <= collapsed.leftPeakRect.top);
    REQUIRE(collapsed.leftPeakRect.right <= collapsed.rightPeakRect.left);
    for(int i=0;i<3;++i){REQUIRE(collapsed.gainSliderRects[i].right<=collapsed.gainEditRects[i].left);REQUIRE(collapsed.gainPercentRects[i].right<=collapsed.muteRect.left);}
    REQUIRE(IsRectEmpty(&collapsed.diagnosticsRect));
    const auto expandedSize = CalculateAudioMixerSizePolicy(true, 144);
    REQUIRE(expandedSize.minimumClient.cx == 1080 && expandedSize.minimumClient.cy == 795);
    const auto expanded = CalculateAudioMixerLayout(true, 144, expandedSize.minimumClient);
    for(int i=0;i<3;++i){REQUIRE(expanded.gainSliderRects[i].right<=expanded.gainEditRects[i].left);REQUIRE(expanded.gainPercentRects[i].right<=expanded.muteRect.left);}
    REQUIRE(expanded.diagnosticsRect.bottom <= expandedSize.minimumClient.cy);
    REQUIRE(expanded.leftPeakRect.bottom <= expanded.diagnosticsRect.top);
    const auto large = CalculateAudioMixerLayout(false, 96, {1000, 700});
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
    REQUIRE(std::isinf(AudioPeakDbfs(0)) && AudioPeakDbfs(0) < 0.0);
    REQUIRE(std::abs(AudioPeakDbfs(32768)) < 0.0001);
    REQUIRE(std::abs(AudioPeakDbfs(16384) + 6.0206) < 0.001);
    REQUIRE(ClassifyAudioPeak(0) == AudioPeakSeverity::Normal);
    REQUIRE(ClassifyAudioPeak(22000) == AudioPeakSeverity::Normal);
    REQUIRE(ClassifyAudioPeak(24000) == AudioPeakSeverity::Warning);
    REQUIRE(ClassifyAudioPeak(32768) == AudioPeakSeverity::Clipping);

    REQUIRE(PeakMagnitude(0) == 0);
    REQUIRE(PeakMagnitude(-1234) == 1234);
    REQUIRE(PeakMagnitude(1234) == 1234);
    REQUIRE(PeakMagnitude(INT16_MIN) == 32768);
    return 0;
}
