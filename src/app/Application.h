#pragma once

#include <windows.h>

struct LaunchOptions {
    bool smokeTest = false;
    bool longSmokeTest = false;
    bool overlaySmokeTest = false;
    bool forceSettings = false;
};

LaunchOptions ParseLaunchOptions(PCWSTR commandLine);
bool ShouldShowStartupSettings(const LaunchOptions& options,
                               bool shiftLaunch,
                               bool skipStartupSettings);
