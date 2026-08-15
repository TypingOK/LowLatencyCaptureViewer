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

void TestNullCommandLineUsesNormalLaunch() {
    const LaunchOptions options = ParseLaunchOptions(nullptr);
    REQUIRE(!options.smokeTest);
    REQUIRE(!options.longSmokeTest);
    REQUIRE(!options.overlaySmokeTest);
    REQUIRE(!options.forceSettings);
    REQUIRE(!options.audioMixerSmokeTest);
}

void TestAudioMixerSmokeModeIsIndependentFromVideoSmokeModes() {
    const LaunchOptions options = ParseLaunchOptions(L"--audio-mixer-smoke-test");
    REQUIRE(options.audioMixerSmokeTest);
    REQUIRE(!options.smokeTest);
    REQUIRE(!options.longSmokeTest);
    REQUIRE(!options.overlaySmokeTest);
}

void TestSmokeVariantsPreserveSubstringCompatibility() {
    const LaunchOptions longOptions = ParseLaunchOptions(L"--smoke-test-60");
    REQUIRE(longOptions.smokeTest);
    REQUIRE(longOptions.longSmokeTest);
    const LaunchOptions overlayOptions =
        ParseLaunchOptions(L"--smoke-test-overlay --force-settings");
    REQUIRE(overlayOptions.smokeTest);
    REQUIRE(overlayOptions.overlaySmokeTest);
    REQUIRE(overlayOptions.forceSettings);
    REQUIRE(!ShouldShowStartupSettings(overlayOptions, false, false));
}

void TestStartupSettingsTruthTable() {
    LaunchOptions normal{};
    REQUIRE(ShouldShowStartupSettings(normal, false, false));
    REQUIRE(!ShouldShowStartupSettings(normal, false, true));
    REQUIRE(ShouldShowStartupSettings(normal, true, true));
}
}

int wmain() {
    TestSmokeTestSkipsStartupSettings();
    TestForceSettingsOverridesSkipPreference();
    TestNullCommandLineUsesNormalLaunch();
    TestAudioMixerSmokeModeIsIndependentFromVideoSmokeModes();
    TestSmokeVariantsPreserveSubstringCompatibility();
    TestStartupSettingsTruthTable();
    return 0;
}
