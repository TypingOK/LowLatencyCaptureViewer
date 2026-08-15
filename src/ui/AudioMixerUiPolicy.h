#pragma once

#include "app/AppTypes.h"
#include <windows.h>
#include <optional>
#include <string_view>
#include <cstdint>

struct AudioMixerSizePolicy { SIZE minimumClient{}; SIZE defaultClient{}; };

struct AudioMixerLayout {
    RECT gainLabelRects[3]{};
    RECT gainSliderRects[3]{};
    RECT gainEditRects[3]{};
    RECT gainPercentRects[3]{};
    RECT muteRect{};
    RECT modeRect{};
    RECT commandRects[6]{};
    RECT connectionRect{};
    RECT inputRect{};
    RECT outputRect{};
    RECT clipRect{};
    RECT leftPeakRect{};
    RECT rightPeakRect{};
    RECT diagnosticsRect{};
};

bool ShouldShowAudioOnlyHelp(RunMode mode, int versionSeen,
                             int currentVersion) noexcept;
AudioMixerSizePolicy CalculateAudioMixerSizePolicy(bool diagnosticsVisible, UINT dpi) noexcept;
AudioMixerLayout CalculateAudioMixerLayout(bool diagnosticsVisible, UINT dpi, SIZE clientSize) noexcept;
std::optional<int> ParseAudioGainPercent(std::wstring_view text) noexcept;
int AdjustAudioGainPercent(int current, UINT virtualKey) noexcept;
std::wstring_view AudioMixerThemeActionLabel(AudioMixerTheme theme) noexcept;
int AudioMixerGainTrackbarPosition(int percent) noexcept;
bool ShouldRefreshEndpointName(uint64_t observed, uint64_t published) noexcept;
bool IsAudioMixerDiagnosticsKey(UINT message, WPARAM key) noexcept;
double AudioPeakDbfs(uint16_t magnitude) noexcept;
enum class AudioPeakSeverity { Normal, Warning, Clipping };
AudioPeakSeverity ClassifyAudioPeak(uint16_t magnitude) noexcept;
