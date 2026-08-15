#include "ui/AudioMixerUiPolicy.h"

bool ShouldShowAudioOnlyHelp(RunMode mode, int versionSeen,
                             int currentVersion) noexcept {
    return mode == RunMode::AudioOnly && versionSeen < currentVersion;
}

bool SpectrumEnabledForWindowState(bool minimized) noexcept {
    return !minimized;
}

AudioMixerLayout CalculateAudioMixerLayout(bool diagnosticsVisible,
                                           UINT dpi) noexcept {
    const auto s = [dpi](int value) {
        return MulDiv(value, static_cast<int>(dpi), USER_DEFAULT_SCREEN_DPI);
    };
    AudioMixerLayout layout{};
    layout.clientSize = {s(600), s(diagnosticsVisible ? 510 : 330)};
    layout.meterRect = {s(18), s(170), s(582), s(215)};
    layout.spectrumRect = {s(18), s(230), s(582), s(320)};
    if (diagnosticsVisible)
        layout.diagnosticsRect = {s(18), s(335), s(582), s(500)};
    return layout;
}

bool IsAudioMixerDiagnosticsKey(UINT message, WPARAM key) noexcept {
    return message == WM_KEYDOWN && key == VK_TAB;
}
