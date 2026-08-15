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

bool Inside(const RECT& rect, SIZE client) {
    return rect.left >= 0 && rect.top >= 0 && rect.right <= client.cx &&
           rect.bottom <= client.cy && rect.left <= rect.right &&
           rect.top <= rect.bottom;
}

bool Separate(const RECT& first, const RECT& second) {
    RECT intersection{};
    return !IntersectRect(&intersection, &first, &second);
}

void RequirePeakLayout(bool diagnostics, UINT dpi, SIZE client) {
    const auto layout = CalculateAudioMixerLayout(diagnostics, dpi, client);
    REQUIRE(Inside(layout.clipRect, client));
    REQUIRE(Inside(layout.leftPeakRect, client));
    REQUIRE(Inside(layout.rightPeakRect, client));
    REQUIRE(Separate(layout.clipRect, layout.leftPeakRect));
    REQUIRE(Separate(layout.clipRect, layout.rightPeakRect));
    REQUIRE(Separate(layout.leftPeakRect, layout.rightPeakRect));
    if (diagnostics) {
        REQUIRE(Inside(layout.diagnosticsRect, client));
        REQUIRE(Separate(layout.leftPeakRect, layout.diagnosticsRect));
        REQUIRE(Separate(layout.rightPeakRect, layout.diagnosticsRect));
        REQUIRE(Separate(layout.clipRect, layout.diagnosticsRect));
    } else {
        REQUIRE(IsRectEmpty(&layout.diagnosticsRect));
    }
}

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
    (void)large;
    for (UINT dpi : {96u, 144u}) {
        for (bool diagnostics : {false, true}) {
            const auto policy = CalculateAudioMixerSizePolicy(diagnostics, dpi);
            RequirePeakLayout(diagnostics, dpi, policy.minimumClient);
            RequirePeakLayout(diagnostics, dpi, policy.defaultClient);
            RequirePeakLayout(diagnostics, dpi,
                              {MulDiv(1200, dpi, 96), MulDiv(800, dpi, 96)});
        }
    }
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
    const auto warningThreshold = static_cast<uint16_t>(
        std::ceil(32768.0 * std::pow(10.0, -3.0 / 20.0)));
    REQUIRE(AudioPeakDbfs(static_cast<uint16_t>(warningThreshold - 1)) < -3.0);
    REQUIRE(AudioPeakDbfs(warningThreshold) >= -3.0);
    REQUIRE(ClassifyAudioPeak(static_cast<uint16_t>(warningThreshold - 1)) ==
            AudioPeakSeverity::Normal);
    REQUIRE(ClassifyAudioPeak(warningThreshold) == AudioPeakSeverity::Warning);
    REQUIRE(ClassifyAudioPeak(32768) == AudioPeakSeverity::Clipping);

    REQUIRE(PeakMagnitude(0) == 0);
    REQUIRE(PeakMagnitude(-1234) == 1234);
    REQUIRE(PeakMagnitude(1234) == 1234);
    REQUIRE(PeakMagnitude(INT16_MIN) == 32768);
    return 0;
}
