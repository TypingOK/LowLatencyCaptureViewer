#include "config/AppSettings.h"
#include "config/SettingsStore.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void Require(bool condition, const char* expression) {
    if (!condition) {
        std::fprintf(stderr, "Requirement failed: %s\n", expression);
        std::abort();
    }
}

#define REQUIRE(expression) Require((expression), #expression)

class TemporarySettingsFile {
public:
    TemporarySettingsFile() {
        wchar_t directory[MAX_PATH]{};
        const DWORD length = GetTempPathW(ARRAYSIZE(directory), directory);
        REQUIRE(length > 0 && length < ARRAYSIZE(directory));

        wchar_t path[MAX_PATH]{};
        REQUIRE(GetTempFileNameW(directory, L"LLC", 0, path) != 0);
        path_ = path;
    }

    ~TemporarySettingsFile() {
        if (!path_.empty()) {
            DeleteFileW(path_.c_str());
        }
    }

    TemporarySettingsFile(const TemporarySettingsFile&) = delete;
    TemporarySettingsFile& operator=(const TemporarySettingsFile&) = delete;

    const std::wstring& Path() const {
        return path_;
    }

private:
    std::wstring path_;
};

void AssertEqual(const AppSettings& actual, const AppSettings& expected) {
    REQUIRE(actual.runMode == expected.runMode); REQUIRE(actual.audioOnlyHelpVersionSeen == expected.audioOnlyHelpVersionSeen);
    REQUIRE(actual.uiLanguage == expected.uiLanguage); REQUIRE(actual.audioMode == expected.audioMode);
    REQUIRE(actual.wasapiBufferMs == expected.wasapiBufferMs); REQUIRE(actual.wasapiSharedPeriodFrames == expected.wasapiSharedPeriodFrames);
    REQUIRE(actual.driftCorrection == expected.driftCorrection); REQUIRE(actual.pcmQueueTargetMs == expected.pcmQueueTargetMs);
    REQUIRE(actual.volumePercent == expected.volumePercent); REQUIRE(actual.allowVolumeBoost == expected.allowVolumeBoost);
    REQUIRE(actual.leftVolumePercent == expected.leftVolumePercent); REQUIRE(actual.rightVolumePercent == expected.rightVolumePercent);
    REQUIRE(actual.channelMode == expected.channelMode); REQUIRE(actual.audioMuted == expected.audioMuted);
    REQUIRE(actual.audioMixerTheme == expected.audioMixerTheme);
    REQUIRE(actual.volumeHudPosition == expected.volumeHudPosition); REQUIRE(actual.muteWhenBackground == expected.muteWhenBackground);
    REQUIRE(actual.presentationMode == expected.presentationMode); REQUIRE(actual.scalingMode == expected.scalingMode);
    REQUIRE(actual.videoPreset == expected.videoPreset); REQUIRE(actual.pixelFormat == expected.pixelFormat);
    REQUIRE(actual.videoFrameRate == expected.videoFrameRate); REQUIRE(actual.captureDeviceId == expected.captureDeviceId);
    REQUIRE(actual.captureAudioDeviceId == expected.captureAudioDeviceId); REQUIRE(actual.audioOutputDeviceId == expected.audioOutputDeviceId);
    REQUIRE(actual.saveLog == expected.saveLog); REQUIRE(actual.showDiagnosticConsole == expected.showDiagnosticConsole);
    REQUIRE(actual.skipStartupSettings == expected.skipStartupSettings); REQUIRE(actual.pixelPerfect == expected.pixelPerfect);
    REQUIRE(actual.relativeWindowSize == expected.relativeWindowSize); REQUIRE(actual.relativeWindowScalePpm == expected.relativeWindowScalePpm);
    REQUIRE(actual.borderlessWindow == expected.borderlessWindow); REQUIRE(actual.windowSnap == expected.windowSnap);
    REQUIRE(actual.hasWindowPosition == expected.hasWindowPosition); REQUIRE(actual.windowX == expected.windowX);
    REQUIRE(actual.windowY == expected.windowY); REQUIRE(actual.monitorDevice == expected.monitorDevice);
}

}  // namespace

int wmain() {
    AppSettings expected{};
    expected.runMode = RunMode::AudioOnly;
    expected.audioOnlyHelpVersionSeen = 2;
    expected.uiLanguage = UiLanguage::English;
    expected.audioMode = AudioMode::WasapiExclusive;
    expected.wasapiBufferMs = 40;
    expected.wasapiSharedPeriodFrames = 480;
    expected.driftCorrection = DriftCorrectionMode::Resample;
    expected.pcmQueueTargetMs = 30;
    expected.volumePercent = 175;
    expected.leftVolumePercent = 150;
    expected.rightVolumePercent = 75;
    expected.channelMode = AudioChannelMode::Swap;
    expected.audioMuted = true;
    expected.audioMixerTheme = AudioMixerTheme::Dark;
    expected.allowVolumeBoost = true;
    expected.volumeHudPosition = VolumeHudPosition::BottomRight;
    expected.muteWhenBackground = true;
    expected.presentationMode = PresentationMode::VSync;
    expected.scalingMode = ScalingMode::Sharp;
    expected.videoPreset = VideoPreset::R3840x2160;
    expected.pixelFormat = VideoPixelFormat::Mjpeg;
    expected.videoFrameRate = 60;
    expected.captureDeviceId = L"video-device-id";
    expected.captureAudioDeviceId = L"capture-audio-device-id";
    expected.audioOutputDeviceId = L"output-device-id";
    expected.saveLog = true;
    expected.showDiagnosticConsole = true;
    expected.skipStartupSettings = true;
    expected.pixelPerfect = false;
    expected.relativeWindowSize = true;
    expected.relativeWindowScalePpm = 777777;
    expected.borderlessWindow = true;
    expected.windowSnap = false;
    // Window position is written independently by PersistWindowPosition.
    expected.hasWindowPosition = false;

    TemporarySettingsFile settingsFile;
    TemporarySettingsFile collisionProbe;
    const std::wstring& path = settingsFile.Path();
    REQUIRE(path != collisionProbe.Path());
    REQUIRE(GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES);
    REQUIRE(GetFileAttributesW(collisionProbe.Path().c_str()) != INVALID_FILE_ATTRIBUTES);

    // A legacy/fresh install has an empty INI.  Its defaults must preserve the
    // existing video+audio behavior while initializing the new mixer controls.
    const AppSettings fresh = LoadSettingsFrom(path);
    REQUIRE(fresh.runMode == RunMode::VideoAndAudio);
    REQUIRE(fresh.audioOnlyHelpVersionSeen == 0);
    REQUIRE(fresh.volumePercent == 100);
    REQUIRE(fresh.leftVolumePercent == 100);
    REQUIRE(fresh.rightVolumePercent == 100);
    REQUIRE(fresh.channelMode == AudioChannelMode::Stereo);
    REQUIRE(!fresh.audioMuted);
    REQUIRE(fresh.audioMixerTheme == AudioMixerTheme::Light);
    REQUIRE(!fresh.saveLog);

    REQUIRE(SaveSettingsTo(expected, path));
    const AppSettings actual = LoadSettingsFrom(path);
    AssertEqual(actual, expected);

    REQUIRE(WritePrivateProfileStringW(L"Window", L"X", L"-140", path.c_str()) != 0);
    REQUIRE(WritePrivateProfileStringW(L"Window", L"Y", L"280", path.c_str()) != 0);
    REQUIRE(WritePrivateProfileStringW(L"Window", L"Monitor", L"\\\\.\\DISPLAY9", path.c_str()) != 0);
    const AppSettings positioned = LoadSettingsFrom(path);
    REQUIRE(positioned.hasWindowPosition);
    REQUIRE(positioned.windowX == -140);
    REQUIRE(positioned.windowY == 280);
    REQUIRE(positioned.monitorDevice == L"\\\\.\\DISPLAY9");

    REQUIRE(WritePrivateProfileStringW(L"Video", L"PixelFormat", L"H.264", path.c_str()) != 0);
    REQUIRE(LoadSettingsFrom(path).pixelFormat == VideoPixelFormat::Auto);
    REQUIRE(WritePrivateProfileStringW(L"Video", L"PixelFormat", L"MP4V", path.c_str()) != 0);
    REQUIRE(LoadSettingsFrom(path).pixelFormat == VideoPixelFormat::Auto);

    REQUIRE(WritePrivateProfileStringW(L"Audio", L"LeftVolume", L"abc", path.c_str()) != 0);
    REQUIRE(WritePrivateProfileStringW(L"Audio", L"RightVolume", L"", path.c_str()) != 0);
    REQUIRE(WritePrivateProfileStringW(L"Audio", L"ChannelMode", L"Unknown", path.c_str()) != 0);
    const AppSettings malformed = LoadSettingsFrom(path);
    REQUIRE(malformed.leftVolumePercent == 100);
    REQUIRE(malformed.rightVolumePercent == 100);
    REQUIRE(malformed.channelMode == AudioChannelMode::Stereo);
    REQUIRE(WritePrivateProfileStringW(L"Audio", L"MixerTheme", L"Unknown", path.c_str()) != 0);
    REQUIRE(LoadSettingsFrom(path).audioMixerTheme == AudioMixerTheme::Light);

    return 0;
}
