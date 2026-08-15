#include "app/Application.h"

#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool value, const char* expression) {
    if (!value) { std::fprintf(stderr, "Requirement failed: %s\n", expression); std::abort(); }
}
#define REQUIRE(expression) Require((expression), #expression)

void TestSmokeTestSkipsStartupSettings() {
    const LaunchOptions options = ParseLaunchOptions(L"--smoke-test");
    REQUIRE(options.smokeTest);
    REQUIRE(!ShouldShowStartupSettings(options, true, false));
}

void TestForceSettingsOverridesSkipPreference() {
    const LaunchOptions options = ParseLaunchOptions(L"--force-settings");
    REQUIRE(options.forceSettings);
    REQUIRE(ShouldShowStartupSettings(options, false, true));
}
}

int wmain() {
    TestSmokeTestSkipsStartupSettings();
    TestForceSettingsOverridesSkipPreference();
    return 0;
}
