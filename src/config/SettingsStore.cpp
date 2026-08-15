#include "config/SettingsStore.h"

#include "config/AppPaths.h"

#include <windows.h>

#include <algorithm>
#include <cerrno>
#include <cwchar>

namespace {

template <size_t N>
void ReadIni(const std::wstring& path, const wchar_t* section,
             const wchar_t* key, const wchar_t* fallback, wchar_t (&value)[N]) {
    GetPrivateProfileStringW(section, key, fallback, value, ARRAYSIZE(value),
                             path.c_str());
}

bool IsOne(const wchar_t* value) { return wcstol(value, nullptr, 10) != 0; }

int ReadBoundedInt(const wchar_t* value, int fallback, int minimum, int maximum) {
    if (!value || !*value) return fallback;
    wchar_t* end = nullptr;
    errno = 0;
    const long parsed = wcstol(value, &end, 10);
    if (errno == ERANGE || end == value || *end != L'\0') return fallback;
    return std::clamp(static_cast<int>(parsed), minimum, maximum);
}

const VideoPresetInfo& VideoPresetInfoFor(VideoPreset preset) {
    for (const auto& info : kVideoPresets) {
        if (info.preset == preset) return info;
    }
    return kVideoPresets[0];
}

const wchar_t* PixelFormatValue(VideoPixelFormat format) {
    switch (format) {
    case VideoPixelFormat::Nv12: return L"NV12";
    case VideoPixelFormat::Yuy2: return L"YUY2";
    case VideoPixelFormat::Mjpeg: return L"MJPEG";
    default: return L"Auto";
    }
}

bool WriteIni(const wchar_t* section, const wchar_t* key, const wchar_t* value,
              const std::wstring& path) {
    return WritePrivateProfileStringW(section, key, value, path.c_str()) != 0;
}

}  // namespace

AppSettings LoadSettingsFrom(const std::wstring& path) {
    AppSettings settings{};
    wchar_t language[16]{}, audio[32]{}, bufferMs[16]{}, sharedPeriodFrames[16]{};
    wchar_t driftCorrection[32]{}, pcmQueueTargetMs[16]{}, volume[16]{};
    wchar_t allowVolumeBoost[8]{}, volumeHudPosition[32]{}, muteWhenBackground[8]{};
    wchar_t audioOutputDeviceId[1024]{}, resolution[32]{}, captureDeviceId[1024]{};
    wchar_t captureAudioDeviceId[1024]{}, pixelFormat[32]{}, frameRate[16]{};
    wchar_t presentation[32]{}, scaling[32]{}, pixelPerfect[8]{};
    wchar_t relativeWindowSize[8]{}, relativeWindowScale[16]{}, borderlessWindow[8]{};
    wchar_t windowSnap[8]{}, windowX[32]{}, windowY[32]{}, monitorDevice[64]{};
    wchar_t saveLog[8]{}, showDiagnosticConsole[8]{}, skipStartupSettings[8]{};
    wchar_t runMode[32]{}, audioOnlyHelpVersionSeen[16]{}, leftVolume[16]{}, rightVolume[16]{};
    wchar_t channelMode[32]{}, audioMuted[8]{}, mixerTheme[16]{};

    ReadIni(path, L"General", L"Language", L"Auto", language);
    ReadIni(path, L"General", L"SkipStartupSettings", L"0", skipStartupSettings);
    ReadIni(path, L"General", L"RunMode", L"VideoAndAudio", runMode);
    ReadIni(path, L"General", L"AudioOnlyHelpVersionSeen", L"0", audioOnlyHelpVersionSeen);
    ReadIni(path, L"Audio", L"Mode", L"Shared", audio);
    ReadIni(path, L"Audio", L"BufferMs", L"20", bufferMs);
    ReadIni(path, L"Audio", L"SharedPeriodFrames", L"0", sharedPeriodFrames);
    ReadIni(path, L"Audio", L"DriftCorrection", L"Off", driftCorrection);
    ReadIni(path, L"Audio", L"PcmQueueTargetMs", L"", pcmQueueTargetMs);
    ReadIni(path, L"Audio", L"Volume", L"100", volume);
    ReadIni(path, L"Audio", L"LeftVolume", L"100", leftVolume);
    ReadIni(path, L"Audio", L"RightVolume", L"100", rightVolume);
    ReadIni(path, L"Audio", L"ChannelMode", L"Stereo", channelMode);
    ReadIni(path, L"Audio", L"Muted", L"0", audioMuted);
    ReadIni(path, L"Audio", L"MixerTheme", L"Light", mixerTheme);
    ReadIni(path, L"Audio", L"AllowVolumeBoost", L"0", allowVolumeBoost);
    ReadIni(path, L"Audio", L"VolumeHudPosition", L"TopLeft", volumeHudPosition);
    ReadIni(path, L"Audio", L"MuteWhenBackground", L"0", muteWhenBackground);
    ReadIni(path, L"Audio", L"OutputDeviceId", L"", audioOutputDeviceId);
    ReadIni(path, L"Video", L"Resolution", L"1920x1080", resolution);
    ReadIni(path, L"Video", L"CaptureDeviceId", L"", captureDeviceId);
    ReadIni(path, L"Video", L"CaptureAudioDeviceId", L"", captureAudioDeviceId);
    ReadIni(path, L"Video", L"PixelFormat", L"Auto", pixelFormat);
    ReadIni(path, L"Video", L"FrameRate", L"0", frameRate);
    ReadIni(path, L"Video", L"Presentation", L"AllowTearing", presentation);
    ReadIni(path, L"Video", L"Scaling", L"Smooth", scaling);
    ReadIni(path, L"Video", L"PixelPerfect", L"1", pixelPerfect);
    ReadIni(path, L"Video", L"RelativeWindowSize", L"0", relativeWindowSize);
    ReadIni(path, L"Video", L"RelativeWindowScalePpm", L"0", relativeWindowScale);
    ReadIni(path, L"Video", L"BorderlessWindow", L"0", borderlessWindow);
    ReadIni(path, L"Window", L"Snap", L"1", windowSnap);
    ReadIni(path, L"Window", L"X", L"", windowX);
    ReadIni(path, L"Window", L"Y", L"", windowY);
    ReadIni(path, L"Window", L"Monitor", L"", monitorDevice);
    ReadIni(path, L"Diagnostics", L"SaveLog", L"0", saveLog);
    ReadIni(path, L"Diagnostics", L"ShowConsole", L"0", showDiagnosticConsole);

    settings.uiLanguage = _wcsicmp(language, L"English") == 0 ? UiLanguage::English :
        _wcsicmp(language, L"Korean") == 0 ? UiLanguage::Korean : UiLanguage::Auto;
    settings.runMode = _wcsicmp(runMode, L"AudioOnly") == 0 ? RunMode::AudioOnly : RunMode::VideoAndAudio;
    settings.audioOnlyHelpVersionSeen = std::max(0, static_cast<int>(wcstol(audioOnlyHelpVersionSeen, nullptr, 10)));
    settings.audioMode = _wcsicmp(audio, L"Exclusive") == 0 ?
        AudioMode::WasapiExclusive : AudioMode::WasapiShared;
    settings.audioMixerTheme = _wcsicmp(mixerTheme, L"Dark") == 0 ?
        AudioMixerTheme::Dark : AudioMixerTheme::Light;
    const int requestedBufferMs = static_cast<int>(wcstol(bufferMs, nullptr, 10));
    for (const int option : kWasapiBufferOptionsMs) {
        if (requestedBufferMs == option) { settings.wasapiBufferMs = option; break; }
    }
    settings.wasapiSharedPeriodFrames = static_cast<UINT32>(wcstoul(sharedPeriodFrames, nullptr, 10));
    settings.driftCorrection = _wcsicmp(driftCorrection, L"Resample") == 0 ?
        DriftCorrectionMode::Resample : DriftCorrectionMode::Off;
    settings.pcmQueueTargetMs = settings.driftCorrection == DriftCorrectionMode::Resample ?
        20 : kLowestPcmQueueMs;
    if (pcmQueueTargetMs[0]) {
        const int requestedQueueMs = static_cast<int>(wcstol(pcmQueueTargetMs, nullptr, 10));
        for (const int option : kPcmQueueOptionsMs) {
            if (requestedQueueMs == option) { settings.pcmQueueTargetMs = option; break; }
        }
    }
    settings.allowVolumeBoost = IsOne(allowVolumeBoost);
    const int loadedVolume = std::clamp(static_cast<int>(wcstol(volume, nullptr, 10)), 0,
        settings.allowVolumeBoost ? kMaximumVolumePercent : 100);
    settings.volumePercent = std::clamp(((loadedVolume + 2) / 5) * 5, 0,
        settings.allowVolumeBoost ? kMaximumVolumePercent : 100);
    settings.leftVolumePercent = ReadBoundedInt(leftVolume, 100, 0, kMaximumVolumePercent);
    settings.rightVolumePercent = ReadBoundedInt(rightVolume, 100, 0, kMaximumVolumePercent);
    settings.channelMode = _wcsicmp(channelMode, L"Mono") == 0 ? AudioChannelMode::Mono :
        _wcsicmp(channelMode, L"LeftToBoth") == 0 ? AudioChannelMode::LeftToBoth :
        _wcsicmp(channelMode, L"RightToBoth") == 0 ? AudioChannelMode::RightToBoth :
        _wcsicmp(channelMode, L"Swap") == 0 ? AudioChannelMode::Swap : AudioChannelMode::Stereo;
    settings.audioMuted = IsOne(audioMuted);
    settings.volumeHudPosition = _wcsicmp(volumeHudPosition, L"TopRight") == 0 ? VolumeHudPosition::TopRight :
        _wcsicmp(volumeHudPosition, L"BottomLeft") == 0 ? VolumeHudPosition::BottomLeft :
        _wcsicmp(volumeHudPosition, L"BottomRight") == 0 ? VolumeHudPosition::BottomRight : VolumeHudPosition::TopLeft;
    settings.muteWhenBackground = IsOne(muteWhenBackground);
    settings.presentationMode = _wcsicmp(presentation, L"VSync") == 0 ?
        PresentationMode::VSync : PresentationMode::AllowTearing;
    settings.scalingMode = _wcsicmp(scaling, L"Sharp") == 0 ? ScalingMode::Sharp : ScalingMode::Smooth;
    settings.audioOutputDeviceId = audioOutputDeviceId;
    settings.captureDeviceId = captureDeviceId;
    settings.captureAudioDeviceId = captureAudioDeviceId;
    settings.pixelFormat = _wcsicmp(pixelFormat, L"NV12") == 0 ? VideoPixelFormat::Nv12 :
        _wcsicmp(pixelFormat, L"YUY2") == 0 ? VideoPixelFormat::Yuy2 :
        _wcsicmp(pixelFormat, L"MJPEG") == 0 ? VideoPixelFormat::Mjpeg :
        VideoPixelFormat::Auto;
    const int savedFrameRate = static_cast<int>(wcstol(frameRate, nullptr, 10));
    settings.videoFrameRate = savedFrameRate > 0 ? savedFrameRate : 0;
    settings.saveLog = IsOne(saveLog);
    settings.showDiagnosticConsole = IsOne(showDiagnosticConsole);
    settings.skipStartupSettings = IsOne(skipStartupSettings);
    settings.videoPreset = _wcsicmp(resolution, L"1920x1080") == 0 ? VideoPreset::R1920x1080 :
        _wcsicmp(resolution, L"3840x2160") == 0 ? VideoPreset::R3840x2160 : VideoPreset::R2560x1440;
    settings.pixelPerfect = IsOne(pixelPerfect);
    settings.relativeWindowSize = IsOne(relativeWindowSize);
    settings.relativeWindowScalePpm = std::clamp(static_cast<int>(wcstol(relativeWindowScale, nullptr, 10)),
        0, kRelativeScaleUnit);
    settings.borderlessWindow = IsOne(borderlessWindow);
    settings.windowSnap = IsOne(windowSnap);
    if (windowX[0] && windowY[0]) {
        settings.hasWindowPosition = true;
        settings.windowX = static_cast<int>(wcstol(windowX, nullptr, 10));
        settings.windowY = static_cast<int>(wcstol(windowY, nullptr, 10));
        settings.monitorDevice = monitorDevice;
    }
    return settings;
}

bool SaveSettingsTo(const AppSettings& settings, const std::wstring& path) {
    const wchar_t* language = settings.uiLanguage == UiLanguage::Korean ? L"Korean" :
        settings.uiLanguage == UiLanguage::English ? L"English" : L"Auto";
    const auto& video = VideoPresetInfoFor(settings.videoPreset);
    wchar_t bufferMs[16]{}, sharedPeriodFrames[16]{}, pcmQueueTargetMs[16]{}, volume[16]{};
    wchar_t leftVolume[16]{}, rightVolume[16]{}, audioOnlyHelpVersionSeen[16]{};
    wchar_t resolution[32]{}, frameRate[16]{}, relativeScale[16]{};
    swprintf_s(bufferMs, L"%d", settings.wasapiBufferMs);
    swprintf_s(sharedPeriodFrames, L"%u", settings.wasapiSharedPeriodFrames);
    swprintf_s(pcmQueueTargetMs, L"%d", settings.pcmQueueTargetMs);
    swprintf_s(volume, L"%d", settings.volumePercent);
    swprintf_s(leftVolume, L"%d", settings.leftVolumePercent);
    swprintf_s(rightVolume, L"%d", settings.rightVolumePercent);
    swprintf_s(audioOnlyHelpVersionSeen, L"%d", settings.audioOnlyHelpVersionSeen);
    swprintf_s(resolution, L"%dx%d", video.width, video.height);
    swprintf_s(frameRate, L"%d", settings.videoFrameRate);
    swprintf_s(relativeScale, L"%d", settings.relativeWindowScalePpm);
    const wchar_t* hudPosition = settings.volumeHudPosition == VolumeHudPosition::TopRight ? L"TopRight" :
        settings.volumeHudPosition == VolumeHudPosition::BottomLeft ? L"BottomLeft" :
        settings.volumeHudPosition == VolumeHudPosition::BottomRight ? L"BottomRight" : L"TopLeft";
    const wchar_t* channelMode = settings.channelMode == AudioChannelMode::Mono ? L"Mono" :
        settings.channelMode == AudioChannelMode::LeftToBoth ? L"LeftToBoth" :
        settings.channelMode == AudioChannelMode::RightToBoth ? L"RightToBoth" :
        settings.channelMode == AudioChannelMode::Swap ? L"Swap" : L"Stereo";
    bool ok = true;
    const auto write = [&](const wchar_t* section, const wchar_t* key, const wchar_t* value) {
        ok = WriteIni(section, key, value, path) && ok;
    };
    write(L"General", L"Language", language); write(L"General", L"SkipStartupSettings", settings.skipStartupSettings ? L"1" : L"0");
    write(L"General", L"RunMode", settings.runMode == RunMode::AudioOnly ? L"AudioOnly" : L"VideoAndAudio");
    write(L"General", L"AudioOnlyHelpVersionSeen", audioOnlyHelpVersionSeen);
    write(L"Audio", L"Mode", settings.audioMode == AudioMode::WasapiExclusive ? L"Exclusive" : L"Shared");
    write(L"Audio", L"BufferMs", bufferMs); write(L"Audio", L"SharedPeriodFrames", sharedPeriodFrames);
    write(L"Audio", L"DriftCorrection", settings.driftCorrection == DriftCorrectionMode::Resample ? L"Resample" : L"Off");
    write(L"Audio", L"PcmQueueTargetMs", pcmQueueTargetMs); write(L"Audio", L"Volume", volume);
    write(L"Audio", L"LeftVolume", leftVolume); write(L"Audio", L"RightVolume", rightVolume);
    write(L"Audio", L"ChannelMode", channelMode); write(L"Audio", L"Muted", settings.audioMuted ? L"1" : L"0");
    write(L"Audio", L"MixerTheme", settings.audioMixerTheme == AudioMixerTheme::Dark ? L"Dark" : L"Light");
    write(L"Audio", L"AllowVolumeBoost", settings.allowVolumeBoost ? L"1" : L"0"); write(L"Audio", L"VolumeHudPosition", hudPosition);
    write(L"Audio", L"MuteWhenBackground", settings.muteWhenBackground ? L"1" : L"0"); write(L"Audio", L"OutputDeviceId", settings.audioOutputDeviceId.c_str());
    write(L"Video", L"Resolution", resolution); write(L"Video", L"CaptureDeviceId", settings.captureDeviceId.c_str());
    write(L"Video", L"CaptureAudioDeviceId", settings.captureAudioDeviceId.c_str()); write(L"Video", L"PixelFormat", PixelFormatValue(settings.pixelFormat));
    write(L"Video", L"FrameRate", frameRate); write(L"Video", L"Presentation", settings.presentationMode == PresentationMode::VSync ? L"VSync" : L"AllowTearing");
    write(L"Video", L"Scaling", settings.scalingMode == ScalingMode::Sharp ? L"Sharp" : L"Smooth");
    write(L"Video", L"PixelPerfect", settings.pixelPerfect ? L"1" : L"0"); write(L"Video", L"RelativeWindowSize", settings.relativeWindowSize ? L"1" : L"0");
    write(L"Video", L"RelativeWindowScalePpm", relativeScale); write(L"Video", L"BorderlessWindow", settings.borderlessWindow ? L"1" : L"0");
    write(L"Window", L"Snap", settings.windowSnap ? L"1" : L"0");
    write(L"Diagnostics", L"SaveLog", settings.saveLog ? L"1" : L"0"); write(L"Diagnostics", L"ShowConsole", settings.showDiagnosticConsole ? L"1" : L"0");
    return ok;
}

AppSettings LoadSettings() {
    MigrateLegacySettings();
    return LoadSettingsFrom(SettingsPath());
}

void SaveSettings(const AppSettings& settings) {
    EnsureUserDataDirectory();
    SaveSettingsTo(settings, SettingsPath());
}
