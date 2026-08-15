#include "app/Application.h"

#include <cwchar>

LaunchOptions ParseLaunchOptions(PCWSTR commandLine) {
    const auto contains = [commandLine](const wchar_t* option) {
        return commandLine && wcsstr(commandLine, option) != nullptr;
    };
    return {contains(L"--smoke-test"),
            contains(L"--smoke-test-60"),
            contains(L"--smoke-test-overlay"),
            contains(L"--force-settings"),
            contains(L"--audio-mixer-smoke-test")};
}

bool ShouldShowStartupSettings(const LaunchOptions& options,
                               bool shiftLaunch,
                               bool skipStartupSettings) {
    return !options.smokeTest &&
           (options.forceSettings || shiftLaunch || !skipStartupSettings);
}
