#pragma once

#include "app/AppTypes.h"
#include "audio/AudioEndpointEnumerator.h"

#include <atomic>
#include <thread>
#include <vector>

struct SettingsDialogState {
    HWND languageLabel = nullptr; HWND languageCombo = nullptr;
    HWND runModeLabel = nullptr; HWND runModeCombo = nullptr;
    HWND audioLabel = nullptr; HWND bufferLabel = nullptr;
    HWND audioOutputLabel = nullptr; HWND volumeHudLabel = nullptr;
    HWND volumeBoostCheck = nullptr; HWND volumeBoostHelp = nullptr;
    HWND driftLabel = nullptr; HWND driftHelp = nullptr;
    HWND pcmQueueLabel = nullptr; HWND pcmQueueHelp = nullptr;
    HWND presentationLabel = nullptr; HWND presentationHelp = nullptr;
    HWND scalingLabel = nullptr; HWND videoLabel = nullptr;
    HWND captureDeviceLabel = nullptr; HWND captureAudioDeviceLabel = nullptr;
    HWND captureAudioStatus = nullptr; HWND pixelFormatLabel = nullptr;
    HWND frameRateLabel = nullptr; HWND videoCapabilityStatus = nullptr;
    HWND audioCombo = nullptr; HWND bufferCombo = nullptr;
    HWND audioOutputCombo = nullptr; HWND volumeHudCombo = nullptr;
    HWND muteBackgroundCheck = nullptr; HWND driftCombo = nullptr;
    HWND pcmQueueCombo = nullptr; HWND audioStatus = nullptr;
    HWND presentationCombo = nullptr; HWND scalingCombo = nullptr;
    HWND videoCombo = nullptr; HWND captureDeviceCombo = nullptr;
    HWND captureAudioDeviceCombo = nullptr; HWND pixelFormatCombo = nullptr;
    HWND frameRateCombo = nullptr; HWND pixelCheck = nullptr;
    HWND relativeSizeCheck = nullptr; HWND relativeSizeWarning = nullptr;
    HWND borderlessCheck = nullptr; HWND windowSnapCheck = nullptr;
    HWND saveLogCheck = nullptr; HWND showConsoleCheck = nullptr;
    HWND skipStartupCheck = nullptr; HWND skipStartupHint = nullptr;
    HWND versionWatermark = nullptr;
    HWND audioOnlyHelpButton = nullptr; HWND captureAudioHelpButton = nullptr;
    HWND startButton = nullptr; HWND cancelButton = nullptr;
    HWND tooltipWindow = nullptr; HWND activeTooltipTarget = nullptr;
    std::vector<HFONT> uiFonts;
    std::thread probeThread;
    std::thread captureAudioProbeThread;
    std::atomic<bool> probeReady{false};
    std::atomic<bool> captureAudioProbeReady{false};
    AudioClient3Support probe{};
    InternalCaptureAudioProbe captureAudioProbe{};
    std::vector<UINT32> sharedPeriodChoices;
    std::vector<CaptureDeviceInfo> captureDevices;
    std::vector<CaptureDeviceInfo> captureAudioDevices;
    std::vector<AudioEndpointInfo> audioEndpoints;
    std::vector<PixelFormatSupport> pixelFormats;
    VideoPreset initialVideoPreset = VideoPreset::R1920x1080;
    HMONITOR currentMonitor = nullptr;
    UINT32 selectedSharedPeriodFrames = 0;
    int selectedBufferMs = kRecommendedWasapiBufferMs;
    bool bufferItemsAreSharedFrames = false;
    bool captureAudioFormatWarning = false;
    bool accepted = false;
};
