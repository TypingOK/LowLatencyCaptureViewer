#include "ui/AudioMixerUiPolicy.h"

bool ShouldShowAudioOnlyHelp(RunMode mode, int versionSeen,
                             int currentVersion) noexcept {
    return mode == RunMode::AudioOnly && versionSeen < currentVersion;
}

bool SpectrumEnabledForWindowState(bool minimized) noexcept {
    return !minimized;
}
