#include "ui/AudioMixerUiPolicy.h"
#include <algorithm>
#include <cwchar>
#include <cmath>
#include <string>

bool ShouldShowAudioOnlyHelp(RunMode mode, int versionSeen,
                             int currentVersion) noexcept {
    return mode == RunMode::AudioOnly && versionSeen < currentVersion;
}

AudioMixerSizePolicy CalculateAudioMixerSizePolicy(bool diagnosticsVisible, UINT dpi) noexcept {
    const auto s = [dpi](int value) {
        return MulDiv(value, static_cast<int>(dpi), USER_DEFAULT_SCREEN_DPI);
    };
    return {{s(720), s(diagnosticsVisible ? 530 : 340)},
            {s(820), s(diagnosticsVisible ? 580 : 380)}};
}

AudioMixerLayout CalculateAudioMixerLayout(bool diagnosticsVisible, UINT dpi,
                                           SIZE clientSize) noexcept {
    const auto s = [dpi](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
    AudioMixerLayout layout{};
    const int left=s(18), right=clientSize.cx-s(18);
    const int rightPanelLeft=clientSize.cx-s(200), gainRight=rightPanelLeft-s(20);
    for(int i=0;i<3;++i){const int y=s(14+i*40);layout.gainLabelRects[i]={left,y+s(4),left+s(62),y+s(28)};layout.gainSliderRects[i]={left+s(67),y,gainRight-s(80),y+s(30)};layout.gainEditRects[i]={gainRight-s(72),y+s(2),gainRight-s(12),y+s(28)};layout.gainPercentRects[i]={gainRight-s(8),y+s(4),gainRight+s(14),y+s(26)};}
    layout.muteRect={rightPanelLeft,s(16),rightPanelLeft+s(90),s(42)};
    layout.modeRect={rightPanelLeft,s(54),right,s(180)};
    for(int i=0;i<6;++i){const int x=left+i*s(86);layout.commandRects[i]={x,s(140),x+s(80),s(170)};}
    layout.connectionRect={left,s(184),right,s(206)};
    layout.inputRect={left,s(210),right,s(232)};
    layout.outputRect={left,s(236),right,s(258)};
    const int peakMiddle=(left+right)/2;
    layout.leftPeakRect={left,s(282),peakMiddle-s(8),s(326)};
    layout.rightPeakRect={peakMiddle+s(8),s(282),right,s(326)};
    layout.clipRect={right-s(180),s(260),right,s(278)};
    const int diagnosticHeight=diagnosticsVisible?s(166):0;
    const int bottom=clientSize.cy-s(12);
    if(diagnosticsVisible) layout.diagnosticsRect={left,bottom-diagnosticHeight,right,bottom};
    return layout;
}

std::optional<int> ParseAudioGainPercent(std::wstring_view text) noexcept {
    if(text.empty()) return std::nullopt;
    std::wstring value(text); wchar_t* end=nullptr;
    const long parsed=std::wcstol(value.c_str(),&end,10);
    if(end==value.c_str() || *end!=L'\0') return std::nullopt;
    return std::clamp(static_cast<int>(parsed),0,200);
}

int AdjustAudioGainPercent(int current, UINT key) noexcept {
    int delta=0;
    if(key==VK_UP) delta=1; else if(key==VK_DOWN) delta=-1;
    else if(key==VK_PRIOR) delta=10; else if(key==VK_NEXT) delta=-10;
    return std::clamp(current+delta,0,200);
}

std::wstring_view AudioMixerThemeActionLabel(AudioMixerTheme theme) noexcept {
    return theme==AudioMixerTheme::Dark ? L"밝게" : L"어둡게";
}

int AudioMixerGainTrackbarPosition(int percent) noexcept {
    return std::clamp(percent,0,200);
}
bool ShouldRefreshEndpointName(uint64_t observed,uint64_t published) noexcept{return observed!=published;}

bool IsAudioMixerDiagnosticsKey(UINT message, WPARAM key) noexcept {
    return message == WM_KEYDOWN && key == VK_TAB;
}

double AudioPeakDbfs(uint16_t magnitude) noexcept {
    if (magnitude == 0) return -INFINITY;
    return 20.0 * std::log10(static_cast<double>(magnitude) / 32768.0);
}

AudioPeakSeverity ClassifyAudioPeak(uint16_t magnitude) noexcept {
    if (magnitude >= 32768) return AudioPeakSeverity::Clipping;
    return AudioPeakDbfs(magnitude) >= -3.0 ? AudioPeakSeverity::Warning
                                            : AudioPeakSeverity::Normal;
}
