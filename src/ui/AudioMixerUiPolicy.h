#pragma once

#include "app/AppTypes.h"
#include <windows.h>
#include <optional>
#include <string_view>

struct AudioMixerSizePolicy { SIZE minimumClient{}; SIZE defaultClient{}; };

struct AudioMixerLayout {
    RECT connectionRect{};
    RECT inputRect{};
    RECT outputRect{};
    RECT clipRect{};
    RECT meterRect{};
    RECT spectrumRect{};
    RECT diagnosticsRect{};
};

bool ShouldShowAudioOnlyHelp(RunMode mode, int versionSeen,
                             int currentVersion) noexcept;
bool SpectrumEnabledForWindowState(bool minimized) noexcept;
AudioMixerSizePolicy CalculateAudioMixerSizePolicy(bool diagnosticsVisible, UINT dpi) noexcept;
AudioMixerLayout CalculateAudioMixerLayout(bool diagnosticsVisible, UINT dpi, SIZE clientSize) noexcept;
std::optional<int> ParseAudioGainPercent(std::wstring_view text) noexcept;
int AdjustAudioGainPercent(int current, UINT virtualKey) noexcept;
std::wstring_view AudioMixerThemeActionLabel(AudioMixerTheme theme) noexcept;
int AudioMixerGainTrackbarPosition(int percent) noexcept;
bool ShouldRefreshEndpointName(uint64_t observed, uint64_t published) noexcept;
bool IsAudioMixerDiagnosticsKey(UINT message, WPARAM key) noexcept;
