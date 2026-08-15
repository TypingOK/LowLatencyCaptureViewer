#pragma once

#include "app/AppTypes.h"

bool ShouldShowAudioOnlyHelp(RunMode mode, int versionSeen,
                             int currentVersion) noexcept;
bool SpectrumEnabledForWindowState(bool minimized) noexcept;
