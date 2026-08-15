#pragma once

#include "app/AppTypes.h"
#include <windows.h>

struct AudioMixerLayout {
    SIZE clientSize{};
    RECT meterRect{};
    RECT spectrumRect{};
    RECT diagnosticsRect{};
};

bool ShouldShowAudioOnlyHelp(RunMode mode, int versionSeen,
                             int currentVersion) noexcept;
bool SpectrumEnabledForWindowState(bool minimized) noexcept;
AudioMixerLayout CalculateAudioMixerLayout(bool diagnosticsVisible,
                                           UINT dpi) noexcept;
bool IsAudioMixerDiagnosticsKey(UINT message, WPARAM key) noexcept;
