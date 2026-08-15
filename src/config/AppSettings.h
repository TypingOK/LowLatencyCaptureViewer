#pragma once

#include "app/AppTypes.h"

struct AppSettings {
    RunMode runMode = RunMode::VideoAndAudio;
    int audioOnlyHelpVersionSeen = 0;
    UiLanguage uiLanguage = UiLanguage::Auto;
    AudioMode audioMode = AudioMode::WasapiShared;
    int wasapiBufferMs = kRecommendedWasapiBufferMs;
    UINT32 wasapiSharedPeriodFrames = 0;
    DriftCorrectionMode driftCorrection = DriftCorrectionMode::Off;
    int pcmQueueTargetMs = kLowestPcmQueueMs;
    int volumePercent = 100;
    int leftVolumePercent = 100;
    int rightVolumePercent = 100;
    AudioChannelMode channelMode = AudioChannelMode::Stereo;
    bool audioMuted = false;
    AudioMixerTheme audioMixerTheme = AudioMixerTheme::Light;
    bool allowVolumeBoost = false;
    VolumeHudPosition volumeHudPosition = VolumeHudPosition::TopLeft;
    bool muteWhenBackground = false;
    PresentationMode presentationMode = PresentationMode::AllowTearing;
    ScalingMode scalingMode = ScalingMode::Smooth;
    VideoPreset videoPreset = VideoPreset::R1920x1080;
    VideoPixelFormat pixelFormat = VideoPixelFormat::Auto;
    int videoFrameRate = 0;
    std::wstring captureDeviceId;
    std::wstring captureAudioDeviceId;
    std::wstring audioOutputDeviceId;
    bool saveLog = false;
    bool showDiagnosticConsole = false;
    bool skipStartupSettings = false;
    bool pixelPerfect = true;
    bool relativeWindowSize = false;
    int relativeWindowScalePpm = 0;
    bool borderlessWindow = false;
    bool windowSnap = true;
    bool hasWindowPosition = false;
    int windowX = 0;
    int windowY = 0;
    std::wstring monitorDevice;
};
