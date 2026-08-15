#include "ui/AudioMixerUiPolicy.h"
#include <algorithm>
#include <cwchar>
#include <string>

bool ShouldShowAudioOnlyHelp(RunMode mode, int versionSeen,
                             int currentVersion) noexcept {
    return mode == RunMode::AudioOnly && versionSeen < currentVersion;
}

bool SpectrumEnabledForWindowState(bool minimized) noexcept {
    return !minimized;
}

AudioMixerSizePolicy CalculateAudioMixerSizePolicy(bool diagnosticsVisible, UINT dpi) noexcept {
    const auto s = [dpi](int value) {
        return MulDiv(value, static_cast<int>(dpi), USER_DEFAULT_SCREEN_DPI);
    };
    return {{s(720), s(diagnosticsVisible ? 600 : 440)},
            {s(820), s(diagnosticsVisible ? 660 : 520)}};
}

AudioMixerLayout CalculateAudioMixerLayout(bool diagnosticsVisible, UINT dpi,
                                           SIZE clientSize) noexcept {
    const auto s = [dpi](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
    AudioMixerLayout layout{};
    const int left=s(18), right=clientSize.cx-s(18);
    layout.connectionRect={left,s(184),right,s(206)};
    layout.inputRect={left,s(210),right,s(232)};
    layout.outputRect={left,s(236),right,s(258)};
    layout.meterRect={left,s(274),right,s(320)};
    layout.clipRect={right-s(180),s(258),right,s(276)};
    const int diagnosticHeight=diagnosticsVisible?s(166):0;
    const int bottom=clientSize.cy-s(12);
    if(diagnosticsVisible) layout.diagnosticsRect={left,bottom-diagnosticHeight,right,bottom};
    const int spectrumBottom=diagnosticsVisible?layout.diagnosticsRect.top-s(14):bottom;
    layout.spectrumRect={left,s(334),right,spectrumBottom};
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
