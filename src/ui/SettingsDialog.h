#pragma once

#include "config/AppSettings.h"

#include <atomic>
#include <windows.h>

bool ShowSettingsDialog(HINSTANCE instance, AppSettings& settings,
                        std::atomic<int>& volumePercent);
