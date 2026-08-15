#include "ui/SettingsDialog.h"
#include "ui/AudioOnlyHelp.h"
#include "ui/SettingsDialogState.h"
#include "app/AppTypes.h"
#include "app/ApplicationPolicy.h"
#include "audio/AudioEndpointEnumerator.h"
#include "capture/DeviceEnumerator.h"
#include "capture/AudioOnlyCaptureGraph.h"
#include "config/SettingsStore.h"
#include "video/VideoFormats.h"
#include "video/VideoTypes.h"

#include <algorithm>
#include <cmath>
#include <commctrl.h>
#include <shellscalingapi.h>
#include <string>

bool IsEnglishUi();
const wchar_t* UiText(const wchar_t* korean);
int RelativeScaleForMonitor(HMONITOR monitor);
InternalCaptureAudioProbe ProbeInternalCaptureAudio(
    const std::wstring& captureDeviceId);

#define UI_TEXT(text) UiText(text)

namespace {
thread_local AppSettings* activeSettings = nullptr;
thread_local std::atomic<int>* activeVolumePercent = nullptr;

AppSettings& ActiveSettings() { return *activeSettings; }
std::atomic<int>& ActiveVolumePercent() { return *activeVolumePercent; }

class ActiveSettingsScope {
public:
    ActiveSettingsScope(AppSettings& settings, std::atomic<int>& volumePercent) {
        activeSettings = &settings;
        activeVolumePercent = &volumePercent;
    }
    ~ActiveSettingsScope() {
        activeSettings = nullptr;
        activeVolumePercent = nullptr;
    }
};
}

constexpr int IDC_SETTINGS_AUDIO = 2001;
constexpr int IDC_SETTINGS_VIDEO = 2002;
constexpr int IDC_SETTINGS_PIXEL = 2003;
constexpr int IDC_SETTINGS_START = 2004;
constexpr int IDC_SETTINGS_CANCEL = 2005;
constexpr int IDC_SETTINGS_BUFFER = 2006;
constexpr int IDC_SETTINGS_BORDERLESS = 2007;
constexpr int IDC_SETTINGS_AUDIO_STATUS = 2008;
constexpr int IDC_SETTINGS_PRESENTATION = 2009;
constexpr int IDC_SETTINGS_VOLUME_HUD = 2010;
constexpr int IDC_SETTINGS_DRIFT = 2011;
constexpr int IDC_SETTINGS_WINDOW_SNAP = 2012;
constexpr int IDC_SETTINGS_RELATIVE_SIZE = 2013;
constexpr int IDC_SETTINGS_DRIFT_HELP = 2014;
constexpr int IDC_SETTINGS_PCM_QUEUE = 2015;
constexpr int IDC_SETTINGS_AUDIO_OUTPUT = 2016;
constexpr int IDC_SETTINGS_CAPTURE_DEVICE = 2017;
constexpr int IDC_SETTINGS_PIXEL_FORMAT = 2018;
constexpr int IDC_SETTINGS_SAVE_LOG = 2019;
constexpr int IDC_SETTINGS_FRAME_RATE = 2020;
constexpr int IDC_SETTINGS_MUTE_BACKGROUND = 2021;
constexpr int IDC_SETTINGS_PRESENTATION_HELP = 2022;
constexpr int IDC_SETTINGS_PCM_QUEUE_HELP = 2023;
constexpr int IDC_SETTINGS_LANGUAGE = 2024;
constexpr int IDC_SETTINGS_SHOW_CONSOLE = 2025;
constexpr int IDC_SETTINGS_CAPTURE_AUDIO_DEVICE = 2026;
constexpr int IDC_SETTINGS_SCALING = 2027;
constexpr int IDC_SETTINGS_SKIP_STARTUP = 2028;
constexpr int IDC_SETTINGS_VOLUME_BOOST = 2029;
constexpr int IDC_SETTINGS_VOLUME_BOOST_HELP = 2030;
constexpr int IDC_SETTINGS_ADVANCED_TOGGLE = 2031;
constexpr int IDC_SETTINGS_RUN_MODE = 2032;
constexpr int IDC_SETTINGS_AUDIO_ONLY_HELP = 2033;
constexpr UINT WM_AUDIOCLIENT3_PROBE_COMPLETE = WM_APP + 73;
constexpr UINT WM_SETTINGS_TOOLTIP_SHOW = WM_APP + 74;
constexpr UINT WM_SETTINGS_TOOLTIP_HIDE = WM_APP + 75;
constexpr UINT WM_CAPTURE_AUDIO_PROBE_COMPLETE = WM_APP + 76;

static int SettingsPixels(int dips, UINT dpi) {
    return MulDiv(dips, dpi ? dpi : USER_DEFAULT_SCREEN_DPI,
                  USER_DEFAULT_SCREEN_DPI);
}

static constexpr int kSettingsClientWidthDip = 950;
static constexpr int kSettingsBasicClientHeightDip = 510;
static constexpr int kSettingsAdvancedClientHeightDip = 640;

static int SettingsClientHeightDip(const SettingsDialogState* state) {
    return state && state->showAdvanced
        ? kSettingsAdvancedClientHeightDip : kSettingsBasicClientHeightDip;
}

static SIZE SettingsDialogOuterSize(HWND hwnd, UINT dpi,
                                    const SettingsDialogState* state) {
    RECT rect{0, 0, SettingsPixels(kSettingsClientWidthDip, dpi),
              SettingsPixels(SettingsClientHeightDip(state), dpi)};
    const DWORD style =
        static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
    const DWORD exStyle =
        static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
    if (!AdjustWindowRectExForDpi(&rect, style, FALSE, exStyle, dpi)) {
        AdjustWindowRectEx(&rect, style, FALSE, exStyle);
    }
    return SIZE{rect.right - rect.left, rect.bottom - rect.top};
}

static void PlaceSettingsControl(HWND control, int x, int y, int width,
                                 int height, UINT dpi) {
    if (!control) return;
    SetWindowPos(control, nullptr, SettingsPixels(x, dpi),
                 SettingsPixels(y, dpi), SettingsPixels(width, dpi),
                 SettingsPixels(height, dpi),
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

static BOOL CALLBACK SetSettingsChildFont(HWND child, LPARAM fontValue) {
    SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(fontValue), FALSE);
    return TRUE;
}

static void ApplySettingsFont(SettingsDialogState* state, HWND hwnd,
                              UINT dpi) {
    if (!state || !hwnd) return;
    HFONT font = CreateFontW(
        -MulDiv(9, dpi ? dpi : USER_DEFAULT_SCREEN_DPI, 72),
        0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    if (!font) return;
    state->uiFonts.push_back(font);
    EnumChildWindows(hwnd, SetSettingsChildFont,
                     reinterpret_cast<LPARAM>(font));
}

static void LayoutSettingsControls(SettingsDialogState* state, UINT dpi) {
    if (!state) return;
    if (!state->showAdvanced) {
        const bool pixelPerfect = state->pixelCheck &&
            SendMessageW(state->pixelCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        const bool relativeSize = state->relativeSizeCheck &&
            SendMessageW(state->relativeSizeCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        const int relativeY = pixelPerfect ? 346 : 382;
        const bool showRelativeWarning = pixelPerfect && relativeSize;
        const int borderlessY = showRelativeWarning
            ? relativeY + 64 : relativeY + 34;

        PlaceSettingsControl(state->audioLabel, 24, 24, 160, 24, dpi);
        PlaceSettingsControl(state->audioCombo, 195, 20, 280, 120, dpi);
        PlaceSettingsControl(state->audioOutputLabel, 24, 68, 160, 24, dpi);
        PlaceSettingsControl(state->audioOutputCombo, 195, 64, 280, 220, dpi);
        // Keep background mute beside the audio choices. Starting immediately
        // on the next launch is an application-behavior preference, so it
        // stays in the lower settings section with its explanatory text.
        PlaceSettingsControl(state->muteBackgroundCheck, 24, 112, 451, 28, dpi);
        // Leave a deliberate gap before application behavior preferences so
        // language and quick start read as a separate category from audio.
        PlaceSettingsControl(state->languageLabel, 24, 180, 160, 24, dpi);
        PlaceSettingsControl(state->languageCombo, 195, 176, 280, 120, dpi);
        PlaceSettingsControl(state->skipStartupCheck, 24, 224, 451, 28, dpi);
        PlaceSettingsControl(state->skipStartupHint, 44, 252, 431, 42, dpi);
        PlaceSettingsControl(state->runModeLabel, 24, 316, 80, 24, dpi);
        PlaceSettingsControl(state->runModeCombo, 105, 312, 185, 100, dpi);
        PlaceSettingsControl(state->audioOnlyHelpButton,300,312,150,26,dpi);
        PlaceSettingsControl(state->advancedToggle, 300, 316, 175, 28, dpi);
        PlaceSettingsControl(state->versionWatermark, 24, 466, 260, 20, dpi);

        PlaceSettingsControl(state->presentationLabel, 505, 24, 95, 24, dpi);
        PlaceSettingsControl(state->presentationHelp, 604, 20, 24, 24, dpi);
        PlaceSettingsControl(state->presentationCombo, 630, 20, 295, 120, dpi);
        PlaceSettingsControl(state->captureDeviceLabel, 505, 68, 120, 24, dpi);
        PlaceSettingsControl(state->captureDeviceCombo, 630, 64, 295, 220, dpi);
        PlaceSettingsControl(state->captureAudioDeviceLabel, 505, 112, 120, 24, dpi);
        PlaceSettingsControl(state->captureAudioDeviceCombo, 630, 108, 295, 220, dpi);
        PlaceSettingsControl(state->captureAudioStatus, 630, 112, 295, 24, dpi);
        PlaceSettingsControl(state->videoLabel, 505, 156, 120, 24, dpi);
        PlaceSettingsControl(state->videoCombo, 630, 152, 295, 120, dpi);
        PlaceSettingsControl(state->pixelFormatLabel, 505, 200, 120, 24, dpi);
        PlaceSettingsControl(state->pixelFormatCombo, 630, 196, 295, 160, dpi);
        PlaceSettingsControl(state->frameRateLabel, 505, 244, 120, 24, dpi);
        PlaceSettingsControl(state->frameRateCombo, 630, 240, 295, 200, dpi);
        PlaceSettingsControl(state->videoCapabilityStatus, 505, 278, 420, 24, dpi);
        PlaceSettingsControl(state->pixelCheck, 505, 312, 420, 28, dpi);
        PlaceSettingsControl(state->scalingLabel, 505, 346, 120, 24, dpi);
        PlaceSettingsControl(state->scalingCombo, 630, 342, 295, 120, dpi);
        PlaceSettingsControl(state->relativeSizeCheck, 505, relativeY, 420, 28, dpi);
        PlaceSettingsControl(state->relativeSizeWarning, 525, relativeY + 28,
                             400, 28, dpi);
        PlaceSettingsControl(state->borderlessCheck, 505, borderlessY, 420, 28, dpi);
        PlaceSettingsControl(state->startButton, 745, 454, 80, 30, dpi);
        PlaceSettingsControl(state->cancelButton, 835, 454, 80, 30, dpi);
        return;
    }

    PlaceSettingsControl(state->audioLabel, 24, 24, 160, 24, dpi);
    PlaceSettingsControl(state->audioCombo, 195, 20, 280, 120, dpi);
    PlaceSettingsControl(state->audioOutputLabel, 24, 68, 160, 24, dpi);
    PlaceSettingsControl(state->audioOutputCombo, 195, 64, 280, 220, dpi);
    PlaceSettingsControl(state->bufferLabel, 24, 112, 160, 24, dpi);
    PlaceSettingsControl(state->bufferCombo, 195, 108, 280, 180, dpi);
    PlaceSettingsControl(state->audioStatus, 24, 148, 451, 28, dpi);
    PlaceSettingsControl(state->volumeHudLabel, 24, 190, 160, 24, dpi);
    PlaceSettingsControl(state->volumeHudCombo, 195, 186, 280, 160, dpi);
    PlaceSettingsControl(state->volumeBoostCheck, 24, 230, 400, 28, dpi);
    PlaceSettingsControl(state->volumeBoostHelp, 438, 226, 24, 24, dpi);
    PlaceSettingsControl(state->muteBackgroundCheck, 24, 274, 451, 28, dpi);
    PlaceSettingsControl(state->driftLabel, 24, 318, 140, 24, dpi);
    PlaceSettingsControl(state->driftHelp, 168, 314, 24, 24, dpi);
    PlaceSettingsControl(state->driftCombo, 195, 314, 280, 120, dpi);
    PlaceSettingsControl(state->pcmQueueLabel, 24, 362, 160, 24, dpi);
    PlaceSettingsControl(state->pcmQueueHelp, 168, 358, 24, 24, dpi);
    PlaceSettingsControl(state->pcmQueueCombo, 195, 358, 280, 140, dpi);
    // Keep application behavior visually separate from the audio controls.
    PlaceSettingsControl(state->languageLabel, 24, 412, 160, 24, dpi);
    PlaceSettingsControl(state->languageCombo, 195, 408, 280, 120, dpi);
    PlaceSettingsControl(state->skipStartupCheck, 24, 456, 451, 28, dpi);
    PlaceSettingsControl(state->skipStartupHint, 44, 484, 431, 42, dpi);
    PlaceSettingsControl(state->runModeLabel, 24, 540, 80, 24, dpi);
    PlaceSettingsControl(state->runModeCombo, 105, 536, 185, 100, dpi);
    PlaceSettingsControl(state->audioOnlyHelpButton,300,536,150,26,dpi);
    PlaceSettingsControl(state->advancedToggle, 300, 540, 175, 28, dpi);
    PlaceSettingsControl(state->versionWatermark, 24, 596, 260, 20, dpi);

    const bool pixelPerfect = state->pixelCheck &&
        SendMessageW(state->pixelCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool relativeSize = state->relativeSizeCheck &&
        SendMessageW(state->relativeSizeCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool showRelativeWarning = pixelPerfect && relativeSize;
    const int borderlessY = showRelativeWarning ? 448 : 412;
    const int snapY = borderlessY + 34;

    PlaceSettingsControl(state->presentationLabel, 505, 24, 95, 24, dpi);
    PlaceSettingsControl(state->presentationHelp, 604, 20, 24, 24, dpi);
    PlaceSettingsControl(state->presentationCombo, 630, 20, 295, 120, dpi);
    PlaceSettingsControl(state->captureDeviceLabel, 505, 68, 120, 24, dpi);
    PlaceSettingsControl(state->captureDeviceCombo, 630, 64, 295, 220, dpi);
    PlaceSettingsControl(state->captureAudioDeviceLabel, 505, 112, 120, 24, dpi);
    PlaceSettingsControl(state->captureAudioDeviceCombo, 630, 108, 295, 220, dpi);
    PlaceSettingsControl(state->captureAudioStatus, 630, 112, 295, 24, dpi);
    PlaceSettingsControl(state->videoLabel, 505, 156, 120, 24, dpi);
    PlaceSettingsControl(state->videoCombo, 630, 152, 295, 120, dpi);
    PlaceSettingsControl(state->pixelFormatLabel, 505, 200, 120, 24, dpi);
    PlaceSettingsControl(state->pixelFormatCombo, 630, 196, 295, 160, dpi);
    PlaceSettingsControl(state->frameRateLabel, 505, 244, 120, 24, dpi);
    PlaceSettingsControl(state->frameRateCombo, 630, 240, 295, 200, dpi);
    PlaceSettingsControl(state->videoCapabilityStatus, 505, 278, 420, 24, dpi);
    // Match the compact layout: choose pixel-perfect first, then its
    // applicable scaling method immediately underneath.
    PlaceSettingsControl(state->pixelCheck, 505, 310, 420, 28, dpi);
    PlaceSettingsControl(state->scalingLabel, 505, 344, 120, 24, dpi);
    PlaceSettingsControl(state->scalingCombo, 630, 340, 295, 120, dpi);
    PlaceSettingsControl(state->relativeSizeCheck, 505, 378, 420, 28, dpi);
    PlaceSettingsControl(state->relativeSizeWarning, 525, 406, 400, 36, dpi);
    // Window behavior stays together; diagnostics are a separate group below.
    PlaceSettingsControl(state->borderlessCheck, 505, borderlessY, 420, 28, dpi);
    PlaceSettingsControl(state->windowSnapCheck, 505, snapY, 420, 28, dpi);
    PlaceSettingsControl(state->saveLogCheck, 505, 524, 420, 28, dpi);
    PlaceSettingsControl(state->showConsoleCheck, 505, 558, 420, 28, dpi);
    PlaceSettingsControl(state->startButton, 745, 590, 80, 30, dpi);
    PlaceSettingsControl(state->cancelButton, 835, 590, 80, 30, dpi);
}

static void SetSettingsControlVisible(HWND control, bool visible) {
    if (!control) return;
    ShowWindow(control, visible ? SW_SHOW : SW_HIDE);
    EnableWindow(control, visible ? TRUE : FALSE);
}

static void UpdateScalingControlVisibility(SettingsDialogState* state) {
    if (!state) return;
    const bool pixelPerfect = state->pixelCheck &&
        SendMessageW(state->pixelCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool visible = state->showAdvanced || !pixelPerfect;
    SetSettingsControlVisible(state->scalingLabel, visible);
    SetSettingsControlVisible(state->scalingCombo, visible);
}

static void UpdateWindowBehaviorVisibility(SettingsDialogState* state) {
    if (!state) return;
    const bool pixelPerfect = state->pixelCheck &&
        SendMessageW(state->pixelCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool relativeSize = state->relativeSizeCheck &&
        SendMessageW(state->relativeSizeCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;

    // These are everyday window-behavior preferences, not advanced tuning.
    // Only show the caveat when the currently selected combination needs it.
    SetSettingsControlVisible(state->relativeSizeCheck, true);
    SetSettingsControlVisible(state->borderlessCheck, true);
    SetSettingsControlVisible(state->relativeSizeWarning,
                              pixelPerfect && relativeSize);
}

static void UpdateAdvancedControlVisibility(SettingsDialogState* state) {
    if (!state) return;
    const bool visible = state->showAdvanced;
    for (HWND control : {
             state->bufferLabel, state->bufferCombo, state->audioStatus,
             state->volumeHudLabel, state->volumeHudCombo,
             state->volumeBoostCheck, state->volumeBoostHelp,
             state->driftLabel, state->driftHelp, state->driftCombo,
             state->pcmQueueLabel, state->pcmQueueHelp, state->pcmQueueCombo,
             state->windowSnapCheck, state->saveLogCheck,
             state->showConsoleCheck}) {
        SetSettingsControlVisible(control, visible);
    }
    UpdateScalingControlVisibility(state);
    UpdateWindowBehaviorVisibility(state);
    SetWindowTextW(state->advancedToggle,
                   UI_TEXT(visible ? L"⌄ 고급 설정 숨기기"
                                   : L"▸ 고급 설정"));
}

static void TrackSettingsTooltip(HWND target, HWND tooltip, bool active) {
    if (!target || !tooltip) return;
    TOOLINFOW tool{};
    tool.cbSize = TTTOOLINFO_V1_SIZE;
    tool.uFlags = TTF_IDISHWND | TTF_TRACK | TTF_ABSOLUTE;
    tool.hwnd = GetParent(target);
    tool.uId = reinterpret_cast<UINT_PTR>(target);
    SendMessageW(tooltip, TTM_TRACKACTIVATE, active ? TRUE : FALSE,
                 reinterpret_cast<LPARAM>(&tool));
}

static void AddSettingsTooltip(SettingsDialogState* state, HWND owner,
                               HWND target, const wchar_t* text) {
    if (!state || !owner || !target || !text) return;
    if (!state->tooltipWindow) {
        state->tooltipWindow = CreateWindowExW(
            WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
            WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
            owner, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!state->tooltipWindow) return;
        SetWindowPos(state->tooltipWindow, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SendMessageW(state->tooltipWindow, TTM_SETMAXTIPWIDTH, 0, 430);
        SendMessageW(state->tooltipWindow, TTM_SETDELAYTIME,
                     TTDT_INITIAL, 250);
    }
    TOOLINFOW tool{};
    // The application intentionally has no Common Controls v6 manifest.  The
    // built-in v5 tooltip rejects the newer structure size on some Windows
    // installations, so register the compatible v1 fields explicitly.
    tool.cbSize = TTTOOLINFO_V1_SIZE;
    tool.uFlags = TTF_IDISHWND | TTF_TRACK | TTF_ABSOLUTE;
    tool.hwnd = owner;
    tool.uId = reinterpret_cast<UINT_PTR>(target);
    tool.lpszText = const_cast<LPWSTR>(text);
    SendMessageW(state->tooltipWindow, TTM_ADDTOOLW, 0,
                 reinterpret_cast<LPARAM>(&tool));
}

static bool IsSettingsHelpControl(const SettingsDialogState* state,
                                  HWND target) {
    return state && (target == state->driftHelp ||
                     target == state->pcmQueueHelp ||
                     target == state->presentationHelp ||
                     target == state->volumeBoostHelp);
}

enum class SettingsHelpTopic {
    Drift,
    PcmQueue,
    Presentation,
    VolumeBoost,
};

static const wchar_t* SettingsHelpText(SettingsHelpTopic topic) {
    if (IsEnglishUi()) {
        switch (topic) {
        case SettingsHelpTopic::Drift:
            return L"Preventing audio tearing · deciding whether correction is needed\n\n"
                   L"The capture and output device clocks can run at slightly different rates. "
                   L"Automatic correction follows that difference with resampling to reduce "
                   L"dropouts or crackling during long sessions. Check the Tab OSD for 10–30 minutes.\n\n"
                   L"'Stable · correction unnecessary' or 'Rare errors · Off can be kept' means "
                   L"you can leave it Off when the audio is clean. If 'Repeated imbalance · "
                   L"correction recommended' continues, enable automatic resampling. Do not judge "
                   L"from errors immediately after startup.\n\n"
                   L"The resampler and PCM safety buffer are independent. 'Resampler correction "
                   L"limit approaching' indicates clock difference; 'Possible PCM buffer shortage' "
                   L"indicates a momentary lack of queued audio; 'Capture packet delay detected' "
                   L"indicates a late input callback. If the resampler is healthy but underruns "
                   L"continue, raise the PCM buffer target first.\n\n"
                   L"The imbalance ppm shown in the OSD is an estimate from accumulated underrun/"
                   L"overrun frames, not a direct hardware-clock measurement. Automatic correction "
                   L"adds a small amount of audio buffering and changes PCM samples.";
        case SettingsHelpTopic::PcmQueue:
            return L"PCM buffer target\n\n"
                   L"The amount of captured audio kept inside the application before playback.\n"
                   L"10 ms is minimum latency, 15 ms is the low-latency target, 20 ms is the stable "
                   L"recommendation, and 30 ms prioritizes stability.\n\n"
                   L"Higher values absorb more scheduling jitter but add the same amount of audio "
                   L"latency. This is independent of the WASAPI output buffer and clock-drift correction.";
        case SettingsHelpTopic::Presentation:
            return L"Presentation mode\n\n"
                   L"Immediate presents the newest frame without waiting for VSync. This minimizes "
                   L"display latency but can show tearing.\n\n"
                   L"VSync follows the monitor refresh and reduces tearing, but may wait for the next "
                   L"refresh interval and can have different pacing on mixed-refresh monitors.";
        case SettingsHelpTopic::VolumeBoost:
            return L"Volume boost above 100%\n\n"
                   L"Allows the mouse wheel to raise the app volume up to 200%. "
                   L"100% is the original PCM level; values above it apply digital gain only inside this app.\n\n"
                   L"No audio buffer or frame queue is added, so this option does not add audio latency. "
                   L"At high source volumes, boosting can clip peaks and cause distortion. Keep it off unless "
                   L"the capture audio is genuinely too quiet.";
        }
    }
    switch (topic) {
    case SettingsHelpTopic::Drift:
        return L"소리 찢어짐 방지 · 보정 필요 확인\n\n"
               L"캡처 장치와 출력 장치의 클록 차이를 자동 리샘플링으로 보정합니다. "
               L"Tab OSD를 10~30분 확인하세요.\n\n"
               L"'안정 · 보정 불필요' 또는 '드문 오류 · 끔 유지 가능'이면 소리에 문제가 "
               L"없는 한 끔을 유지해도 됩니다. '반복 불균형 · 보정 권장'이 계속 보이면 "
               L"자동 리샘플링을 권장합니다. 시작 직후 오류만으로 판단하지 마세요.\n\n"
               L"리샘플러와 PCM 안전 대기량은 서로 독립입니다. '리샘플러 보정 한계 접근'은 "
               L"클록 차이, 'PCM 버퍼 부족 가능'은 순간 버퍼 여유 부족, '캡처 패킷 지연 감지'는 "
               L"입력 콜백 지연을 뜻합니다. 리샘플러가 정상인데 underrun이 나면 PCM 버퍼 "
               L"목표를 먼저 높이세요.\n\n"
               L"OSD의 불균형 ppm은 누적 underrun/overrun으로 계산한 참고값이며 실제 하드웨어 "
               L"클록을 직접 측정한 값은 아닙니다. 자동 보정은 작은 오디오 대기량을 추가하고 "
               L"PCM 샘플을 변경합니다.";
    case SettingsHelpTopic::PcmQueue:
        return L"PCM 버퍼 목표 안내\n\n"
               L"캡처 오디오를 재생 전에 확보하는 프로그램 내부 대기량입니다.\n"
               L"10ms는 최저 지연, 15ms는 저지연 목표, 20ms는 안정 권장, 30ms는 안정성 우선 "
               L"설정입니다.\n\n"
               L"값을 높이면 순간적인 입력 지연을 흡수할 여유가 커지지만, 그만큼 오디오 지연이 "
               L"늘어납니다. WASAPI 출력 버퍼와 클록 드리프트 보정과는 독립적으로 조정됩니다.";
    case SettingsHelpTopic::Presentation:
        return L"화면 표시 방식 안내\n\n"
               L"저지연: VSync 대기 없이 최신 프레임을 즉시 표시합니다. 표시 지연을 줄이는 대신 "
               L"화면 경계가 맞지 않을 때 찢어짐이 보일 수 있습니다.\n\n"
               L"VSync: 모니터 주기에 맞춰 표시해 찢어짐을 줄입니다. 대신 다음 표시 주기까지 "
               L"기다릴 수 있어 지연이 늘어날 수 있고, 주사율이 다른 모니터에서는 프레임 페이싱이 "
               L"달라질 수 있습니다.";
    case SettingsHelpTopic::VolumeBoost:
        return L"100% 이상 볼륨 증폭 안내\n\n"
               L"마우스 휠로 앱 음량을 최대 200%까지 올릴 수 있게 합니다. 100%는 원본 PCM 크기이고, "
               L"그 이상은 이 앱 안에서만 디지털 증폭을 적용합니다.\n\n"
               L"추가 오디오 버퍼나 프레임 큐를 만들지 않으므로 오디오 지연은 늘지 않습니다. 다만 원본 "
               L"소리가 이미 큰 경우에는 피크가 잘려 왜곡될 수 있으니, 실제로 음량이 부족할 때만 켜세요.";
    }
    return L"";
}

static bool SettingsUsesSharedMode(const SettingsDialogState* state) {
    return state && SendMessageW(state->audioCombo, CB_GETCURSEL, 0, 0) == 0;
}

static void RememberCurrentBufferChoice(SettingsDialogState* state) {
    if (!state || !state->bufferCombo) return;
    const LRESULT index = SendMessageW(state->bufferCombo, CB_GETCURSEL, 0, 0);
    if (index < 0) return;
    const LRESULT value = SendMessageW(state->bufferCombo, CB_GETITEMDATA,
                                       static_cast<WPARAM>(index), 0);
    if (value == CB_ERR) return;
    if (state->bufferItemsAreSharedFrames) {
        state->selectedSharedPeriodFrames = static_cast<UINT32>(value);
    } else {
        state->selectedBufferMs = static_cast<int>(value);
    }
}

static std::vector<UINT32> BuildSharedPeriodChoices(
    const AudioClient3Support& support) {
    std::vector<UINT32> choices;
    auto add = [&](UINT32 requested) {
        const UINT32 value = ClosestSupportedSharedPeriod(requested, support);
        if (value) choices.push_back(value);
    };

    add(support.minimumFrames);
    for (const int ms : kWasapiBufferOptionsMs) {
        add(static_cast<UINT32>(ms * kSampleRate / 1000));
    }
    add(support.defaultFrames);
    std::sort(choices.begin(), choices.end());
    choices.erase(std::unique(choices.begin(), choices.end()), choices.end());
    return choices;
}

static void PopulateSettingsBufferCombo(SettingsDialogState* state) {
    if (!state || !state->bufferCombo) return;
    SendMessageW(state->bufferCombo, CB_RESETCONTENT, 0, 0);

    const bool useSharedFrames = SettingsUsesSharedMode(state) &&
                                 state->probeReady.load(std::memory_order_acquire) &&
                                 state->probe.supported;
    state->bufferItemsAreSharedFrames = useSharedFrames;

    if (useSharedFrames) {
        state->sharedPeriodChoices = BuildSharedPeriodChoices(state->probe);
        UINT32 desired = state->selectedSharedPeriodFrames;
        if (!desired) {
            desired = static_cast<UINT32>(state->selectedBufferMs *
                                          kSampleRate / 1000);
        }
        size_t selected = 0;
        UINT32 smallestDifference = UINT32_MAX;
        for (size_t i = 0; i < state->sharedPeriodChoices.size(); ++i) {
            const UINT32 frames = state->sharedPeriodChoices[i];
            wchar_t label[96]{};
            const double ms = 1000.0 * frames / kSampleRate;
            if (frames == state->probe.defaultFrames) {
                swprintf_s(label, UI_TEXT(L"%.2f ms (권장)"), ms);
            } else if (frames == state->probe.minimumFrames) {
                swprintf_s(label, UI_TEXT(L"%.2f ms (최저)"), ms);
            } else {
                swprintf_s(label, L"%.2f ms", ms);
            }
            const LRESULT index = SendMessageW(
                state->bufferCombo, CB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(label));
            SendMessageW(state->bufferCombo, CB_SETITEMDATA,
                         static_cast<WPARAM>(index), frames);
            const UINT32 difference = frames > desired ? frames - desired
                                                        : desired - frames;
            if (difference < smallestDifference) {
                smallestDifference = difference;
                selected = i;
            }
        }
        if (!state->sharedPeriodChoices.empty()) {
            SendMessageW(state->bufferCombo, CB_SETCURSEL,
                         static_cast<WPARAM>(selected), 0);
            state->selectedSharedPeriodFrames =
                state->sharedPeriodChoices[selected];
        }
        return;
    }

    size_t selected = 0;
    for (size_t i = 0; i < ARRAYSIZE(kWasapiBufferOptionsMs); ++i) {
        wchar_t label[64]{};
        if (kWasapiBufferOptionsMs[i] == kRecommendedWasapiBufferMs) {
            swprintf_s(label, UI_TEXT(L"%d ms (권장)"), kWasapiBufferOptionsMs[i]);
        } else {
            swprintf_s(label, L"%d ms", kWasapiBufferOptionsMs[i]);
        }
        const LRESULT index = SendMessageW(
            state->bufferCombo, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(label));
        SendMessageW(state->bufferCombo, CB_SETITEMDATA,
                     static_cast<WPARAM>(index), kWasapiBufferOptionsMs[i]);
        if (kWasapiBufferOptionsMs[i] == state->selectedBufferMs) selected = i;
    }
    SendMessageW(state->bufferCombo, CB_SETCURSEL,
                 static_cast<WPARAM>(selected), 0);
}

static void UpdateAudioClient3Status(SettingsDialogState* state) {
    if (!state || !state->audioStatus) return;
    if (!state->probeReady.load(std::memory_order_acquire)) {
        SetWindowTextW(state->audioStatus, UI_TEXT(L"Shared 저지연 지원 확인 중…"));
        return;
    }

    wchar_t status[200]{};
    if (state->probe.supported) {
        swprintf_s(status,
                   UI_TEXT(L"IAudioClient3 지원됨 · Shared %.2f–%.2f ms · 검사 %.1f ms"),
                   1000.0 * state->probe.minimumFrames / kSampleRate,
                   1000.0 * state->probe.maximumFrames / kSampleRate,
                   state->probe.probeMilliseconds);
    } else {
        swprintf_s(status,
                   UI_TEXT(L"IAudioClient3 사용 불가 · 기본 Shared로 자동 전환 (0x%08X)"),
                   static_cast<unsigned>(state->probe.result));
    }
    SetWindowTextW(state->audioStatus, status);
}

static std::wstring SelectedAudioEndpointId(
    const SettingsDialogState* state) {
    if (!state || !state->audioOutputCombo) return {};
    const LRESULT index = SendMessageW(
        state->audioOutputCombo, CB_GETCURSEL, 0, 0);
    if (index <= 0 || static_cast<size_t>(index - 1) >=
                          state->audioEndpoints.size()) return {};
    return state->audioEndpoints[static_cast<size_t>(index - 1)].id;
}

static std::wstring SelectedCaptureDeviceId(
    const SettingsDialogState* state) {
    if (!state || !state->captureDeviceCombo) return {};
    const LRESULT index = SendMessageW(
        state->captureDeviceCombo, CB_GETCURSEL, 0, 0);
    if (index <= 0 || static_cast<size_t>(index - 1) >=
                          state->captureDevices.size()) return {};
    return state->captureDevices[static_cast<size_t>(index - 1)].id;
}

static std::wstring SelectedCaptureAudioDeviceId(
    const SettingsDialogState* state) {
    if (!state || !state->captureAudioDeviceCombo) return {};
    const LRESULT index = SendMessageW(
        state->captureAudioDeviceCombo, CB_GETCURSEL, 0, 0);
    if (index <= 0 || static_cast<size_t>(index - 1) >=
                          state->captureAudioDevices.size()) return {};
    return state->captureAudioDevices[static_cast<size_t>(index - 1)].id;
}

static void UpdateVideoCapabilityStatus(SettingsDialogState* state);

static bool AudioOnlySelected(const SettingsDialogState* state) {
    return state && state->runModeCombo &&
        SendMessageW(state->runModeCombo, CB_GETCURSEL, 0, 0) == 1;
}

static void UpdateRunModeUi(SettingsDialogState* state) {
    if (!state) return;
    const bool audioOnly = AudioOnlySelected(state);
    for (HWND control : {state->presentationLabel,state->presentationHelp,
             state->presentationCombo,state->videoLabel,state->videoCombo,
             state->pixelFormatLabel,state->pixelFormatCombo,
             state->frameRateLabel,state->frameRateCombo,state->pixelCheck,
             state->scalingLabel,state->scalingCombo,state->relativeSizeCheck,
             state->relativeSizeWarning,state->borderlessCheck,
             state->windowSnapCheck}) {
        SetSettingsControlVisible(control,!audioOnly);
    }
    SetSettingsControlVisible(state->audioOnlyHelpButton,audioOnly);
    if (!audioOnly) { UpdateVideoCapabilityStatus(state); return; }
    const auto probe=ProbeExactCapturePcm(SelectedCaptureDeviceId(state),
                                         SelectedCaptureAudioDeviceId(state));
    EnableWindow(state->startButton,probe.available?TRUE:FALSE);
    std::wstring message=probe.available
        ? UI_TEXT(L"오디오 입력 확인됨: 48 kHz / 16-bit / stereo PCM")
        : UI_TEXT(L"48 kHz / 16-bit / stereo PCM required");
    if(!probe.deviceName.empty()){message+=L" · ";message+=probe.deviceName;}
    SetWindowTextW(state->videoCapabilityStatus,message.c_str());
    SetSettingsControlVisible(state->videoCapabilityStatus,true);
}

static void UpdateCaptureAudioSelectionUi(SettingsDialogState* state) {
    if (!state || !state->captureAudioDeviceLabel ||
        !state->captureAudioDeviceCombo || !state->captureAudioStatus) {
        return;
    }
    const bool explicitSeparateDevice = !SelectedCaptureAudioDeviceId(state).empty();
    const InternalCaptureAudioState probeState =
        state->captureAudioProbeReady.load(std::memory_order_acquire)
            ? state->captureAudioProbe.state
            : InternalCaptureAudioState::Checking;

    SetWindowTextW(state->captureAudioDeviceLabel,
                   UI_TEXT(L"캡처 오디오 장치"));
    if (explicitSeparateDevice ||
        probeState == InternalCaptureAudioState::SeparateDeviceNeeded ||
        probeState == InternalCaptureAudioState::Unknown) {
        SetSettingsControlVisible(state->captureAudioDeviceCombo, true);
        SetSettingsControlVisible(state->captureAudioStatus, false);
        return;
    }

    SetSettingsControlVisible(state->captureAudioDeviceCombo, false);
    SetSettingsControlVisible(state->captureAudioStatus, true);
    if (probeState == InternalCaptureAudioState::Available) {
        SetWindowTextW(state->captureAudioStatus,
                       UI_TEXT(L"영상 장치 내부 오디오 감지됨 · 자동 사용"));
    } else {
        SetWindowTextW(state->captureAudioStatus,
                       UI_TEXT(L"내부 오디오 확인 중…"));
    }
}

static void StartCaptureAudioProbe(SettingsDialogState* state, HWND hwnd) {
    if (!state || !hwnd) return;
    if (state->captureAudioProbeThread.joinable()) {
        state->captureAudioProbeThread.join();
    }
    state->captureAudioProbeReady.store(false, std::memory_order_release);
    EnableWindow(state->captureDeviceCombo, FALSE);
    UpdateCaptureAudioSelectionUi(state);
    const std::wstring captureDeviceId = SelectedCaptureDeviceId(state);
    state->captureAudioProbeThread = std::thread(
        [state, hwnd, captureDeviceId]() {
            const InternalCaptureAudioProbe probe =
                ProbeInternalCaptureAudio(captureDeviceId);
            state->captureAudioProbe = probe;
            state->captureAudioProbeReady.store(true,
                                                std::memory_order_release);
            PostMessageW(hwnd, WM_CAPTURE_AUDIO_PROBE_COMPLETE, 0, 0);
        });
}

static VideoPixelFormat SelectedPixelFormat(
    const SettingsDialogState* state) {
    if (!state || !state->pixelFormatCombo) return VideoPixelFormat::Auto;
    const LRESULT index = SendMessageW(
        state->pixelFormatCombo, CB_GETCURSEL, 0, 0);
    if (index < 0) return VideoPixelFormat::Auto;
    const LRESULT value = SendMessageW(
        state->pixelFormatCombo, CB_GETITEMDATA,
        static_cast<WPARAM>(index), 0);
    return value == CB_ERR ? VideoPixelFormat::Auto
                           : static_cast<VideoPixelFormat>(value);
}

static bool HasRealtimeRawVideoFormat(
    const std::vector<PixelFormatSupport>& formats) {
    return std::any_of(formats.begin(), formats.end(),
                       [](const PixelFormatSupport& support) {
                           return (support.format == VideoPixelFormat::Nv12 ||
                                   support.format == VideoPixelFormat::Yuy2) &&
                                  support.selectedFps >= 30;
                       });
}

static void UpdateVideoCapabilityStatus(SettingsDialogState* state) {
    if (!state) return;

    const bool supported = !state->pixelFormats.empty();
    if (state->pixelFormatCombo) {
        EnableWindow(state->pixelFormatCombo, supported ? TRUE : FALSE);
    }
    if (state->frameRateCombo) {
        EnableWindow(state->frameRateCombo, supported ? TRUE : FALSE);
    }
    if (state->startButton) {
        EnableWindow(state->startButton, supported ? TRUE : FALSE);
    }
    if (!state->videoCapabilityStatus) return;

    std::wstring message;
    if (!supported) {
        message = UI_TEXT(L"지원 모드 없음: 다른 장치 또는 해상도를 선택하세요.");
    } else {
        message = UI_TEXT(L"자동 인식: ");
        const bool rawAvailable = HasRealtimeRawVideoFormat(
            state->pixelFormats);
        bool firstFormat = true;
        for (const auto format : {VideoPixelFormat::Nv12,
                                  VideoPixelFormat::Yuy2,
                                  VideoPixelFormat::Mjpeg}) {
            if (rawAvailable && IsCompressedVideoFormat(format)) continue;
            std::vector<int> frameRates;
            for (const auto& support : state->pixelFormats) {
                if (support.format == format) {
                    frameRates.push_back(support.selectedFps);
                }
            }
            if (frameRates.empty()) continue;
            std::sort(frameRates.begin(), frameRates.end(), std::greater<int>());
            frameRates.erase(std::unique(frameRates.begin(), frameRates.end()),
                             frameRates.end());
            if (!firstFormat) message += L"  ·  ";
            message += PixelFormatName(format);
            message += L" ";
            for (size_t i = 0; i < frameRates.size(); ++i) {
                if (i != 0) message += L"/";
                message += std::to_wstring(frameRates[i]);
            }
            message += L" fps";
            firstFormat = false;
        }
    }
    SetWindowTextW(state->videoCapabilityStatus, message.c_str());
}

static void PopulateFrameRateCombo(SettingsDialogState* state) {
    if (!state || !state->frameRateCombo) return;
    int desiredFrameRate = ActiveSettings().videoFrameRate;
    const LRESULT oldIndex = SendMessageW(
        state->frameRateCombo, CB_GETCURSEL, 0, 0);
    if (oldIndex >= 0) {
        const LRESULT oldValue = SendMessageW(
            state->frameRateCombo, CB_GETITEMDATA,
            static_cast<WPARAM>(oldIndex), 0);
        if (oldValue != CB_ERR) desiredFrameRate = static_cast<int>(oldValue);
    }
    SendMessageW(state->frameRateCombo, CB_RESETCONTENT, 0, 0);
    if (state->pixelFormats.empty()) {
        const LRESULT noModeIndex = SendMessageW(
            state->frameRateCombo, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(UI_TEXT(L"지원 프레임 없음")));
        SendMessageW(state->frameRateCombo, CB_SETITEMDATA,
                     static_cast<WPARAM>(noModeIndex), 0);
        SendMessageW(state->frameRateCombo, CB_SETCURSEL,
                     static_cast<WPARAM>(noModeIndex), 0);
        return;
    }
    const LRESULT autoIndex = SendMessageW(
        state->frameRateCombo, CB_ADDSTRING, 0,
        reinterpret_cast<LPARAM>(UI_TEXT(L"자동 선택 (권장 프레임)")));
    SendMessageW(state->frameRateCombo, CB_SETITEMDATA,
                 static_cast<WPARAM>(autoIndex), 0);
    LRESULT selectedIndex = autoIndex;
    const VideoPixelFormat selectedFormat = SelectedPixelFormat(state);
    std::vector<int> frameRates;
    for (const auto& support : state->pixelFormats) {
        if (selectedFormat != VideoPixelFormat::Auto &&
            support.format != selectedFormat) continue;
        frameRates.push_back(support.selectedFps);
    }
    std::sort(frameRates.begin(), frameRates.end(), std::greater<int>());
    frameRates.erase(std::unique(frameRates.begin(), frameRates.end()),
                     frameRates.end());
    for (const int fps : frameRates) {
        wchar_t label[64]{};
        swprintf_s(label, L"%d fps", fps);
        const LRESULT index = SendMessageW(
            state->frameRateCombo, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(label));
        SendMessageW(state->frameRateCombo, CB_SETITEMDATA,
                     static_cast<WPARAM>(index), fps);
        if (fps == desiredFrameRate) selectedIndex = index;
    }
    SendMessageW(state->frameRateCombo, CB_SETCURSEL,
                 static_cast<WPARAM>(selectedIndex), 0);
}

static void PopulatePixelFormatCombo(SettingsDialogState* state) {
    if (!state || !state->pixelFormatCombo || !state->frameRateCombo ||
        !state->videoCombo) return;
    const LRESULT videoIndex = SendMessageW(
        state->videoCombo, CB_GETCURSEL, 0, 0);
    if (videoIndex < 0 || videoIndex >=
                            static_cast<LRESULT>(ARRAYSIZE(kVideoPresets))) {
        return;
    }
    const auto& preset = kVideoPresets[videoIndex];
    VideoPixelFormat desiredFormat = ActiveSettings().pixelFormat;
    if (SendMessageW(state->pixelFormatCombo, CB_GETCOUNT, 0, 0) > 0) {
        desiredFormat = SelectedPixelFormat(state);
    }
    state->pixelFormats = ProbePixelFormats(
        SelectedCaptureDeviceId(state), preset.width, preset.height);
    SendMessageW(state->pixelFormatCombo, CB_RESETCONTENT, 0, 0);
    if (state->pixelFormats.empty()) {
        const LRESULT noModeIndex = SendMessageW(
            state->pixelFormatCombo, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(UI_TEXT(L"지원 포맷 없음")));
        SendMessageW(state->pixelFormatCombo, CB_SETITEMDATA,
                     static_cast<WPARAM>(noModeIndex),
                     static_cast<LPARAM>(VideoPixelFormat::Auto));
        SendMessageW(state->pixelFormatCombo, CB_SETCURSEL,
                     static_cast<WPARAM>(noModeIndex), 0);
        PopulateFrameRateCombo(state);
        UpdateVideoCapabilityStatus(state);
        return;
    }
    LRESULT autoIndex = SendMessageW(
        state->pixelFormatCombo, CB_ADDSTRING, 0,
        reinterpret_cast<LPARAM>(UI_TEXT(L"자동 선택 (NV12 우선 · 권장)")));
    SendMessageW(state->pixelFormatCombo, CB_SETITEMDATA,
                 static_cast<WPARAM>(autoIndex),
                 static_cast<LPARAM>(VideoPixelFormat::Auto));
    LRESULT selectedIndex = autoIndex;
    const bool rawAvailable = HasRealtimeRawVideoFormat(state->pixelFormats);
    for (const auto format : {VideoPixelFormat::Nv12,
                              VideoPixelFormat::Yuy2,
                              VideoPixelFormat::Mjpeg}) {
        if (rawAvailable && IsCompressedVideoFormat(format)) continue;
        const bool available = std::any_of(
            state->pixelFormats.begin(), state->pixelFormats.end(),
            [format](const PixelFormatSupport& support) {
                return support.format == format;
            });
        if (!available) continue;
        const wchar_t* label = format == VideoPixelFormat::Nv12
            ? L"NV12 8-bit 4:2:0"
            : format == VideoPixelFormat::Yuy2
                ? L"YUY2 8-bit 4:2:2"
                : UI_TEXT(L"MJPEG (실험적 압축 호환)");
        const LRESULT index = SendMessageW(
            state->pixelFormatCombo, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(label));
        SendMessageW(state->pixelFormatCombo, CB_SETITEMDATA,
                     static_cast<WPARAM>(index),
                     static_cast<LPARAM>(format));
        if (format == desiredFormat) selectedIndex = index;
    }
    SendMessageW(state->pixelFormatCombo, CB_SETCURSEL,
                 static_cast<WPARAM>(selectedIndex), 0);
    PopulateFrameRateCombo(state);
    UpdateVideoCapabilityStatus(state);
}

static void FollowSettingsDialogMonitor(SettingsDialogState* state,
                                        HMONITOR monitor) {
    if (!state || !monitor ||
        monitor == state->currentMonitor) {
        return;
    }
    state->currentMonitor = monitor;
}

static void FinishSettingsDialog(HWND hwnd, SettingsDialogState* state, bool accepted) {
    if (!state) return;

    if (accepted) {
        const AppSettings settingsBeforeEdit = ActiveSettings();
        ActiveSettings().runMode = AudioOnlySelected(state)
            ? RunMode::AudioOnly : RunMode::VideoAndAudio;
        const VideoPreset previousVideoPreset = ActiveSettings().videoPreset;
        const bool previouslyRelative = ActiveSettings().relativeWindowSize;
        RememberCurrentBufferChoice(state);
        const LRESULT audioIndex = SendMessageW(
            state->audioCombo, CB_GETCURSEL, 0, 0);
        const LRESULT videoIndex = SendMessageW(
            state->videoCombo, CB_GETCURSEL, 0, 0);
        const LRESULT presentationIndex = SendMessageW(
            state->presentationCombo, CB_GETCURSEL, 0, 0);
        const LRESULT scalingIndex = SendMessageW(
            state->scalingCombo, CB_GETCURSEL, 0, 0);
        const LRESULT volumeHudIndex = SendMessageW(
            state->volumeHudCombo, CB_GETCURSEL, 0, 0);
        const LRESULT driftIndex = SendMessageW(
            state->driftCombo, CB_GETCURSEL, 0, 0);
        const LRESULT pcmQueueIndex = SendMessageW(
            state->pcmQueueCombo, CB_GETCURSEL, 0, 0);
        const LRESULT pixelFormatIndex = SendMessageW(
            state->pixelFormatCombo, CB_GETCURSEL, 0, 0);
        const LRESULT frameRateIndex = SendMessageW(
            state->frameRateCombo, CB_GETCURSEL, 0, 0);
        const LRESULT languageIndex = SendMessageW(
            state->languageCombo, CB_GETCURSEL, 0, 0);
        if (languageIndex >= 0 && languageIndex <= 2) {
            ActiveSettings().uiLanguage = static_cast<UiLanguage>(languageIndex);
        }
        if (audioIndex == 1) {
            ActiveSettings().audioMode = AudioMode::WasapiExclusive;
        } else {
            ActiveSettings().audioMode = AudioMode::WasapiShared;
        }
        if (videoIndex >= 0 && videoIndex < static_cast<LRESULT>(ARRAYSIZE(kVideoPresets))) {
            ActiveSettings().videoPreset = kVideoPresets[videoIndex].preset;
        }
        ActiveSettings().presentationMode = presentationIndex == 1
                                          ? PresentationMode::VSync
                                          : PresentationMode::AllowTearing;
        ActiveSettings().scalingMode = scalingIndex == 1
            ? ScalingMode::Sharp : ScalingMode::Smooth;
        ActiveSettings().wasapiBufferMs = state->selectedBufferMs;
        if (volumeHudIndex >= 0 && volumeHudIndex <= 3) {
            ActiveSettings().volumeHudPosition =
                static_cast<VolumeHudPosition>(volumeHudIndex);
        }
        ActiveSettings().driftCorrection = driftIndex == 1
                                         ? DriftCorrectionMode::Resample
                                         : DriftCorrectionMode::Off;
        if (pcmQueueIndex >= 0) {
            const LRESULT queueMs = SendMessageW(
                state->pcmQueueCombo, CB_GETITEMDATA,
                static_cast<WPARAM>(pcmQueueIndex), 0);
            if (queueMs != CB_ERR) {
                ActiveSettings().pcmQueueTargetMs = static_cast<int>(queueMs);
            }
        }
        if (audioIndex == 0 && state->probeReady.load(std::memory_order_acquire) &&
            state->probe.supported) {
            ActiveSettings().wasapiSharedPeriodFrames =
                state->selectedSharedPeriodFrames;
        }
        ActiveSettings().audioOutputDeviceId = SelectedAudioEndpointId(state);
        ActiveSettings().captureDeviceId = SelectedCaptureDeviceId(state);
        ActiveSettings().captureAudioDeviceId = SelectedCaptureAudioDeviceId(state);
        if (pixelFormatIndex >= 0) {
            const LRESULT value = SendMessageW(
                state->pixelFormatCombo, CB_GETITEMDATA,
                static_cast<WPARAM>(pixelFormatIndex), 0);
            ActiveSettings().pixelFormat = value == CB_ERR
                ? VideoPixelFormat::Auto
                : static_cast<VideoPixelFormat>(value);
        }
        if (frameRateIndex >= 0) {
            const LRESULT value = SendMessageW(
                state->frameRateCombo, CB_GETITEMDATA,
                static_cast<WPARAM>(frameRateIndex), 0);
            ActiveSettings().videoFrameRate = value == CB_ERR
                                            ? 0 : static_cast<int>(value);
        }
        ActiveSettings().saveLog = SendMessageW(
            state->saveLogCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        ActiveSettings().showDiagnosticConsole = SendMessageW(
            state->showConsoleCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        ActiveSettings().skipStartupSettings = SendMessageW(
            state->skipStartupCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        ActiveSettings().muteWhenBackground = SendMessageW(
            state->muteBackgroundCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        ActiveSettings().allowVolumeBoost = SendMessageW(
            state->volumeBoostCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        if (!ActiveSettings().allowVolumeBoost &&
            ActiveVolumePercent().load(std::memory_order_acquire) > 100) {
            ActiveVolumePercent().store(100, std::memory_order_release);
        }
        ActiveSettings().volumePercent = ActiveVolumePercent().load(
            std::memory_order_acquire);
        ActiveSettings().pixelPerfect = SendMessageW(
            state->pixelCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        ActiveSettings().relativeWindowSize = SendMessageW(
            state->relativeSizeCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        if (ActiveSettings().relativeWindowSize) {
            if (ActiveSettings().pixelPerfect ||
                !previouslyRelative ||
                previousVideoPreset != ActiveSettings().videoPreset ||
                ActiveSettings().relativeWindowScalePpm <= 0) {
                // Use the settings dialog's monitor as the sizing context;
                // the saved viewer monitor is only a fallback.
                HMONITOR baselineMonitor = state->currentMonitor;
                if (!baselineMonitor && ActiveSettings().hasWindowPosition) {
                    baselineMonitor = MonitorFromPoint(
                        POINT{ActiveSettings().windowX, ActiveSettings().windowY},
                        MONITOR_DEFAULTTONULL);
                }
                if (!baselineMonitor) {
                    baselineMonitor = MonitorFromWindow(
                        hwnd, MONITOR_DEFAULTTONEAREST);
                }
                ActiveSettings().relativeWindowScalePpm = RelativeScaleForMonitor(
                    baselineMonitor);
            }
        }
        ActiveSettings().borderlessWindow = SendMessageW(
            state->borderlessCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        ActiveSettings().windowSnap = SendMessageW(
            state->windowSnapCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
        if (ActiveSettings().runMode == RunMode::AudioOnly) {
            RestoreVideoSettingsForAudioOnly(ActiveSettings(),
                                             settingsBeforeEdit);
        }
        SaveSettings(ActiveSettings());
    }

    state->accepted = accepted;
    DestroyWindow(hwnd);
}

static LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg,
                                         WPARAM wParam, LPARAM lParam) {
    auto* state = reinterpret_cast<SettingsDialogState*>(
        GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    if (msg == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        state = static_cast<SettingsDialogState*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }

    switch (msg) {
    case WM_CREATE: {
        const HINSTANCE instance = reinterpret_cast<LPCREATESTRUCTW>(lParam)->hInstance;
        auto makeLabel = [&](const wchar_t* text, int x, int y) {
            return CreateWindowExW(0, L"STATIC", text,
                                   WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
                                   x, y, 160, 24, hwnd, nullptr, instance, nullptr);
        };

        state->audioLabel = makeLabel(UI_TEXT(L"오디오 출력 모드"), 24, 24);
        state->audioCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            180, 20, 210, 120, hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SETTINGS_AUDIO)), instance, nullptr);
        SendMessageW(state->audioCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(
                         UI_TEXT(L"WASAPI Shared (호환성 우선 · 권장)")));
        SendMessageW(state->audioCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(
                         UI_TEXT(L"WASAPI Exclusive (지연 최소화 · 장치 독점)")));
        SendMessageW(state->audioCombo, CB_SETCURSEL,
                     ActiveSettings().audioMode == AudioMode::WasapiExclusive ? 1 : 0, 0);

        state->audioOutputLabel = makeLabel(UI_TEXT(L"WASAPI 출력 장치"), 24, 68);
        state->audioOutputCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            150, 64, 250, 220, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_AUDIO_OUTPUT)),
            instance, nullptr);
        SendMessageW(state->audioOutputCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(
                         UI_TEXT(L"Windows 기본 출력 장치 따라가기 (권장)")));
        LRESULT selectedAudioEndpoint = 0;
        for (size_t i = 0; i < state->audioEndpoints.size(); ++i) {
            std::wstring label = state->audioEndpoints[i].name;
            if (state->audioEndpoints[i].isDefault) label += UI_TEXT(L" (현재 기본)");
            SendMessageW(state->audioOutputCombo, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(label.c_str()));
            if (state->audioEndpoints[i].id ==
                ActiveSettings().audioOutputDeviceId) {
                selectedAudioEndpoint = static_cast<LRESULT>(i + 1);
            }
        }
        SendMessageW(state->audioOutputCombo, CB_SETCURSEL,
                     selectedAudioEndpoint, 0);

        state->selectedBufferMs = ActiveSettings().wasapiBufferMs;
        state->selectedSharedPeriodFrames =
            ActiveSettings().wasapiSharedPeriodFrames;

        state->bufferLabel = makeLabel(UI_TEXT(L"WASAPI 출력 버퍼"), 24, 68);
        state->bufferCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            180, 64, 210, 180, hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SETTINGS_BUFFER)),
            instance, nullptr);
        PopulateSettingsBufferCombo(state);

        state->audioStatus = CreateWindowExW(
            0, L"STATIC", UI_TEXT(L"Shared 저지연 지원 확인 중…"),
            WS_CHILD | WS_VISIBLE,
            24, 104, 370, 22, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_AUDIO_STATUS)),
            instance, nullptr);

        state->volumeHudLabel = makeLabel(UI_TEXT(L"볼륨 HUD 위치"), 24, 142);
        state->volumeHudCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            180, 138, 210, 160, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_VOLUME_HUD)),
            instance, nullptr);
        for (const wchar_t* label : {UI_TEXT(L"좌측 상단 (기본)"), UI_TEXT(L"우측 상단"),
                                     UI_TEXT(L"좌측 하단"), UI_TEXT(L"우측 하단")}) {
            SendMessageW(state->volumeHudCombo, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(label));
        }
        SendMessageW(
            state->volumeHudCombo, CB_SETCURSEL,
            static_cast<WPARAM>(ActiveSettings().volumeHudPosition), 0);

        state->volumeBoostCheck = CreateWindowExW(
            0, L"BUTTON", UI_TEXT(L"100% 이상 볼륨 증폭 허용 (최대 200%)"),
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
            24, 230, 400, 28, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_VOLUME_BOOST)),
            instance, nullptr);
        SendMessageW(state->volumeBoostCheck, BM_SETCHECK,
                     ActiveSettings().allowVolumeBoost
                         ? BST_CHECKED : BST_UNCHECKED, 0);
        state->volumeBoostHelp = CreateWindowExW(
            0, L"BUTTON", L"?", WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                BS_PUSHBUTTON,
            438, 226, 24, 24, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_VOLUME_BOOST_HELP)),
            instance, nullptr);
        AddSettingsTooltip(
            state, hwnd, state->volumeBoostHelp,
            SettingsHelpText(SettingsHelpTopic::VolumeBoost));

        state->driftLabel = makeLabel(UI_TEXT(L"클록 드리프트 보정"), 24, 226);
        state->driftHelp = CreateWindowExW(
            0, L"BUTTON", L"?", WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                BS_PUSHBUTTON,
            162, 222, 24, 24, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_DRIFT_HELP)),
            instance, nullptr);
        AddSettingsTooltip(
            state, hwnd, state->driftHelp,
            SettingsHelpText(SettingsHelpTopic::Drift));
        state->driftCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            192, 222, 228, 120, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_DRIFT)),
            instance, nullptr);
        SendMessageW(state->driftCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(
                         UI_TEXT(L"끔 (원본 PCM · 음질 우선)")));
        SendMessageW(state->driftCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(
                         UI_TEXT(L"자동 리샘플링 (장시간 안정성 권장)")));
        SendMessageW(
            state->driftCombo, CB_SETCURSEL,
            ActiveSettings().driftCorrection == DriftCorrectionMode::Resample
                ? 1 : 0,
            0);

        state->pcmQueueLabel = makeLabel(UI_TEXT(L"PCM 버퍼 목표"), 24, 274);
        state->pcmQueueHelp = CreateWindowExW(
            0, L"BUTTON", L"?", WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                BS_PUSHBUTTON,
            162, 270, 24, 24, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_PCM_QUEUE_HELP)),
            instance, nullptr);
        AddSettingsTooltip(
            state, hwnd, state->pcmQueueHelp,
            SettingsHelpText(SettingsHelpTopic::PcmQueue));
        state->pcmQueueCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            180, 270, 210, 140, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_PCM_QUEUE)),
            instance, nullptr);
        const wchar_t* queueLabels[] = {
            UI_TEXT(L"10 ms (최저 지연)"),
            UI_TEXT(L"15 ms (저지연 목표)"),
            UI_TEXT(L"20 ms (안정 권장)"),
            UI_TEXT(L"30 ms (안정성 우선)" )};
        size_t selectedQueue = 0;
        for (size_t i = 0; i < ARRAYSIZE(kPcmQueueOptionsMs); ++i) {
            const LRESULT index = SendMessageW(
                state->pcmQueueCombo, CB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(queueLabels[i]));
            SendMessageW(state->pcmQueueCombo, CB_SETITEMDATA,
                         static_cast<WPARAM>(index),
                         kPcmQueueOptionsMs[i]);
            if (ActiveSettings().pcmQueueTargetMs == kPcmQueueOptionsMs[i]) {
                selectedQueue = i;
            }
        }
        SendMessageW(state->pcmQueueCombo, CB_SETCURSEL,
                     static_cast<WPARAM>(selectedQueue), 0);

        state->muteBackgroundCheck = CreateWindowExW(
            0, L"BUTTON", UI_TEXT(L"백그라운드에서 자동 음소거"),
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
            24, 358, 390, 28, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_MUTE_BACKGROUND)),
            instance, nullptr);
        SendMessageW(state->muteBackgroundCheck, BM_SETCHECK,
                     ActiveSettings().muteWhenBackground
                         ? BST_CHECKED : BST_UNCHECKED, 0);

        state->languageLabel = makeLabel(
            UI_TEXT(L"언어 / Language"), 24, 392);
        state->languageCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            180, 388, 210, 120, hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SETTINGS_LANGUAGE)),
            instance, nullptr);
        SendMessageW(state->languageCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(L"Auto (Windows language)"));
        SendMessageW(state->languageCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(L"한국어"));
        SendMessageW(state->languageCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(L"English"));
        SendMessageW(state->languageCombo, CB_SETCURSEL,
                     static_cast<WPARAM>(ActiveSettings().uiLanguage), 0);

        state->skipStartupCheck = CreateWindowExW(
            0, L"BUTTON", UI_TEXT(L"다음 실행부터 바로 시작"),
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
            24, 436, 451, 28, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_SKIP_STARTUP)),
            instance, nullptr);
        SendMessageW(state->skipStartupCheck, BM_SETCHECK,
                     ActiveSettings().skipStartupSettings
                         ? BST_CHECKED : BST_UNCHECKED, 0);
        state->skipStartupHint = CreateWindowExW(
            0, L"STATIC", UI_TEXT(
                L"저장된 설정으로 바로 실행 · Shift 실행 또는 F2로 설정 열기"),
            WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
            44, 424, 431, 42, hwnd, nullptr, instance, nullptr);
        state->runModeLabel = makeLabel(UI_TEXT(L"실행 모드"),24,500);
        state->runModeCombo = CreateWindowExW(
            0,L"COMBOBOX",nullptr,WS_CHILD|WS_VISIBLE|CBS_DROPDOWNLIST|WS_TABSTOP,
            105,496,185,100,hwnd,reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SETTINGS_RUN_MODE)),instance,nullptr);
        SendMessageW(state->runModeCombo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(UI_TEXT(L"영상 + 오디오")));
        SendMessageW(state->runModeCombo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(UI_TEXT(L"오디오 전용")));
        SendMessageW(state->runModeCombo,CB_SETCURSEL,ActiveSettings().runMode==RunMode::AudioOnly?1:0,0);
        state->advancedToggle = CreateWindowExW(
            0, L"BUTTON", UI_TEXT(L"▸ 고급 설정"),
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
            24, 520, 190, 28, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_ADVANCED_TOGGLE)),
            instance, nullptr);
        state->audioOnlyHelpButton=CreateWindowExW(0,L"BUTTON",UI_TEXT(L"오디오 전용 도움말"),WS_CHILD|WS_VISIBLE|WS_TABSTOP,300,496,150,26,hwnd,reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SETTINGS_AUDIO_ONLY_HELP)),instance,nullptr);
        state->versionWatermark = CreateWindowExW(
            0, L"STATIC", kAppVersionLabel,
            WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
            24, 596, 260, 20, hwnd, nullptr, instance, nullptr);
        EnableWindow(state->versionWatermark, FALSE);

        state->presentationLabel = makeLabel(UI_TEXT(L"화면 표시 방식"), 24, 274);
        state->presentationCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            180, 270, 210, 120, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_PRESENTATION)),
            instance, nullptr);
        SendMessageW(state->presentationCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(UI_TEXT(L"저지연")));
        SendMessageW(state->presentationCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(L"VSync"));
        SendMessageW(state->presentationCombo, CB_SETCURSEL,
                     ActiveSettings().presentationMode == PresentationMode::VSync
                         ? 1 : 0, 0);
        state->presentationHelp = CreateWindowExW(
            0, L"BUTTON", L"?", WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                BS_PUSHBUTTON,
            604, 20, 24, 24, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_PRESENTATION_HELP)),
            instance, nullptr);
        AddSettingsTooltip(
            state, hwnd, state->presentationHelp,
            SettingsHelpText(SettingsHelpTopic::Presentation));

        state->captureDeviceLabel = makeLabel(UI_TEXT(L"캡처 장치"), 430, 68);
        state->captureDeviceCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            550, 64, 245, 220, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_CAPTURE_DEVICE)),
            instance, nullptr);
        SendMessageW(state->captureDeviceCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(
                         UI_TEXT(L"자동 선택 (GC573 우선 · 권장)")));
        LRESULT selectedCaptureDevice = 0;
        for (size_t i = 0; i < state->captureDevices.size(); ++i) {
            std::wstring label = state->captureDevices[i].name;
            std::wstring lowered = label;
            std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                           ::towlower);
            if (lowered.find(L"gc573") == std::wstring::npos &&
                lowered.find(L"live gamer 4k") == std::wstring::npos) {
                label += UI_TEXT(L" (실험적)");
            }
            SendMessageW(state->captureDeviceCombo, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(label.c_str()));
            if (state->captureDevices[i].id == ActiveSettings().captureDeviceId) {
                selectedCaptureDevice = static_cast<LRESULT>(i + 1);
            }
        }
        SendMessageW(state->captureDeviceCombo, CB_SETCURSEL,
                     selectedCaptureDevice, 0);

        state->captureAudioDeviceLabel = makeLabel(
            UI_TEXT(L"캡처 오디오 장치"), 430, 112);
        state->captureAudioDeviceCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            550, 108, 245, 220, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_CAPTURE_AUDIO_DEVICE)),
            instance, nullptr);
        SendMessageW(state->captureAudioDeviceCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(UI_TEXT(
                         L"자동 선택 (영상 장치 오디오 우선 · 권장)")));
        LRESULT selectedCaptureAudioDevice = 0;
        for (size_t i = 0; i < state->captureAudioDevices.size(); ++i) {
            const std::wstring& label = state->captureAudioDevices[i].name;
            SendMessageW(state->captureAudioDeviceCombo, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(label.c_str()));
            if (state->captureAudioDevices[i].id ==
                ActiveSettings().captureAudioDeviceId) {
                selectedCaptureAudioDevice = static_cast<LRESULT>(i + 1);
            }
        }
        SendMessageW(state->captureAudioDeviceCombo, CB_SETCURSEL,
                     selectedCaptureAudioDevice, 0);
        state->captureAudioStatus = CreateWindowExW(
            0, L"STATIC", UI_TEXT(L"내부 오디오 확인 중…"),
            WS_CHILD | SS_LEFTNOWORDWRAP,
            550, 108, 245, 24, hwnd, nullptr, instance, nullptr);

        state->videoLabel = makeLabel(UI_TEXT(L"캡처 해상도"), 430, 156);
        state->videoCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            550, 152, 245, 120, hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SETTINGS_VIDEO)), instance, nullptr);
        for (const auto& info : kVideoPresets) {
            SendMessageW(state->videoCombo, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(info.label));
        }
        size_t selectedVideo = 0;
        for (size_t i = 0; i < ARRAYSIZE(kVideoPresets); ++i) {
            if (kVideoPresets[i].preset == state->initialVideoPreset) {
                selectedVideo = i;
                break;
            }
        }
        SendMessageW(state->videoCombo, CB_SETCURSEL,
                     static_cast<WPARAM>(selectedVideo), 0);

        state->pixelFormatLabel = makeLabel(UI_TEXT(L"픽셀 포맷"), 430, 156);
        state->pixelFormatCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            550, 152, 245, 160, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_PIXEL_FORMAT)),
            instance, nullptr);
        state->frameRateLabel = makeLabel(UI_TEXT(L"프레임"), 430, 200);
        state->frameRateCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            550, 196, 245, 200, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_FRAME_RATE)),
            instance, nullptr);
        state->videoCapabilityStatus = CreateWindowExW(
            0, L"STATIC", UI_TEXT(L"지원 모드 확인 중..."),
            WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
            430, 234, 365, 24, hwnd, nullptr, instance, nullptr);
        PopulatePixelFormatCombo(state);

        state->scalingLabel = makeLabel(UI_TEXT(L"화면 확대 방식"), 430, 274);
        state->scalingCombo = CreateWindowExW(
            0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            550, 270, 245, 120, hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SETTINGS_SCALING)),
            instance, nullptr);
        SendMessageW(state->scalingCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(UI_TEXT(L"부드럽게")));
        SendMessageW(state->scalingCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(UI_TEXT(L"선명하게")));
        SendMessageW(state->scalingCombo, CB_SETCURSEL,
                     ActiveSettings().scalingMode == ScalingMode::Sharp ? 1 : 0, 0);

        state->pixelCheck = CreateWindowExW(
            0, L"BUTTON", UI_TEXT(L"Pixel-perfect (1:1 · 창 크기 고정)"),
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
            24, 362, 250, 28, hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SETTINGS_PIXEL)), instance, nullptr);
        SendMessageW(state->pixelCheck, BM_SETCHECK,
                     ActiveSettings().pixelPerfect ? BST_CHECKED : BST_UNCHECKED, 0);

        state->relativeSizeCheck = CreateWindowExW(
            0, L"BUTTON", UI_TEXT(L"모니터 이동 시 상대적 창 크기 유지 (독립 옵션)"),
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
            24, 396, 390, 28, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_RELATIVE_SIZE)),
            instance, nullptr);
        SendMessageW(state->relativeSizeCheck, BM_SETCHECK,
                     ActiveSettings().relativeWindowSize
                         ? BST_CHECKED : BST_UNCHECKED, 0);

        state->relativeSizeWarning = CreateWindowExW(
            0, L"STATIC",
            UI_TEXT(L"※ Pixel-perfect와 함께 켜면 모니터 이동 시 1:1이 깨질 수 있습니다."),
            WS_CHILD | WS_VISIBLE,
            44, 424, 411, 24, hwnd, nullptr, instance, nullptr);

        state->borderlessCheck = CreateWindowExW(
            0, L"BUTTON", UI_TEXT(L"제목 표시줄 숨기기 (borderless 창)"),
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
            24, 430, 300, 28, hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SETTINGS_BORDERLESS)),
            instance, nullptr);
        SendMessageW(state->borderlessCheck, BM_SETCHECK,
                     ActiveSettings().borderlessWindow ? BST_CHECKED : BST_UNCHECKED, 0);

        state->windowSnapCheck = CreateWindowExW(
            0, L"BUTTON", UI_TEXT(L"창을 모니터 가장자리에 스냅 (권장)"),
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
            24, 464, 330, 28, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_WINDOW_SNAP)),
            instance, nullptr);
        SendMessageW(state->windowSnapCheck, BM_SETCHECK,
                     ActiveSettings().windowSnap ? BST_CHECKED : BST_UNCHECKED, 0);

        state->saveLogCheck = CreateWindowExW(
            0, L"BUTTON", UI_TEXT(L"진단 로그 파일 저장 (사용자 폴더)"),
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
            430, 374, 365, 28, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_SAVE_LOG)),
            instance, nullptr);
        SendMessageW(state->saveLogCheck, BM_SETCHECK,
                     ActiveSettings().saveLog ? BST_CHECKED : BST_UNCHECKED, 0);

        state->showConsoleCheck = CreateWindowExW(
            0, L"BUTTON", UI_TEXT(L"진단 콘솔 창 표시"),
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
            430, 408, 365, 28, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_SETTINGS_SHOW_CONSOLE)),
            instance, nullptr);
        SendMessageW(state->showConsoleCheck, BM_SETCHECK,
                     ActiveSettings().showDiagnosticConsole
                         ? BST_CHECKED : BST_UNCHECKED, 0);

        state->startButton = CreateWindowExW(
            0, L"BUTTON", UI_TEXT(L"시작"), WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP,
            285, 520, 80, 30, hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SETTINGS_START)), instance, nullptr);
        state->cancelButton = CreateWindowExW(
            0, L"BUTTON", UI_TEXT(L"취소"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
            375, 520, 80, 30, hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SETTINGS_CANCEL)), instance, nullptr);
        UpdateVideoCapabilityStatus(state);

        const UINT initialDpi = GetDpiForWindow(hwnd);
        ApplySettingsFont(state, hwnd, initialDpi);
        LayoutSettingsControls(state, initialDpi);
        UpdateAdvancedControlVisibility(state);
        UpdateRunModeUi(state);
        RedrawWindow(hwnd, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN |
                         RDW_UPDATENOW);

        const std::wstring endpointId = SelectedAudioEndpointId(state);
        state->probeThread = std::thread([state, hwnd, endpointId]() {
            state->probe = ProbeAudioClient3Support(endpointId);
            state->probeReady.store(true, std::memory_order_release);
            PostMessageW(hwnd, WM_AUDIOCLIENT3_PROBE_COMPLETE, 0, 0);
        });
        StartCaptureAudioProbe(state, hwnd);
        return 0;
    }

    case WM_MOVE: {
        if (state && state->videoCombo) {
            HMONITOR monitor =
                MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            POINT cursor{};
            if (!monitor && GetCursorPos(&cursor)) {
                monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
            }
            FollowSettingsDialogMonitor(state, monitor);
        }
        break;
    }

    case WM_DPICHANGED: {
        const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left,
                     suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        ApplySettingsFont(state, hwnd, HIWORD(wParam));
        LayoutSettingsControls(state, HIWORD(wParam));
        RedrawWindow(hwnd, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN |
                         RDW_UPDATENOW);
        return 0;
    }

    case WM_GETDPISCALEDSIZE:
        if (lParam) {
            *reinterpret_cast<SIZE*>(lParam) =
                SettingsDialogOuterSize(hwnd, static_cast<UINT>(wParam), state);
            return TRUE;
        }
        break;

    case WM_ACTIVATE:
        if (LOWORD(wParam) != WA_INACTIVE) {
            RedrawWindow(hwnd, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN |
                             RDW_UPDATENOW);
        }
        break;

    case WM_AUDIOCLIENT3_PROBE_COMPLETE:
        UpdateAudioClient3Status(state);
        if (SettingsUsesSharedMode(state)) {
            RememberCurrentBufferChoice(state);
            PopulateSettingsBufferCombo(state);
        }
        return 0;

    case WM_CAPTURE_AUDIO_PROBE_COMPLETE:
        if (state) {
            EnableWindow(state->captureDeviceCombo, TRUE);
            UpdateCaptureAudioSelectionUi(state);
            UpdateRunModeUi(state);
        }
        return 0;

    case WM_SETTINGS_TOOLTIP_SHOW: {
        const HWND target = reinterpret_cast<HWND>(wParam);
        const HWND tooltip = reinterpret_cast<HWND>(lParam);
        if (state && IsSettingsHelpControl(state, target) &&
            tooltip == state->tooltipWindow) {
            if (state->activeTooltipTarget &&
                state->activeTooltipTarget != target) {
                TrackSettingsTooltip(state->activeTooltipTarget, tooltip,
                                     false);
            }
            POINT cursor{};
            GetCursorPos(&cursor);
            SendMessageW(tooltip, TTM_TRACKPOSITION, 0,
                         MAKELPARAM(cursor.x + 16, cursor.y + 20));
            TrackSettingsTooltip(target, tooltip, true);
            state->activeTooltipTarget = target;
        }
        return 0;
    }

    case WM_SETTINGS_TOOLTIP_HIDE: {
        const HWND target = reinterpret_cast<HWND>(wParam);
        const HWND tooltip = reinterpret_cast<HWND>(lParam);
        if (state && target == state->activeTooltipTarget &&
            IsSettingsHelpControl(state, target) &&
            tooltip == state->tooltipWindow) {
            RECT targetRect{};
            POINT cursor{};
            GetWindowRect(target, &targetRect);
            GetCursorPos(&cursor);
            if (PtInRect(&targetRect, cursor)) return 0;
            TrackSettingsTooltip(target, tooltip, false);
            state->activeTooltipTarget = nullptr;
        }
        return 0;
    }

    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_SETTINGS_RUN_MODE &&
            HIWORD(wParam) == CBN_SELCHANGE) {
            UpdateRunModeUi(state);
            return 0;
        }
        if(LOWORD(wParam)==IDC_SETTINGS_AUDIO_ONLY_HELP&&HIWORD(wParam)==BN_CLICKED){ShowAudioOnlyHelp(GetModuleHandleW(nullptr),hwnd,1,ActiveSettings().audioOnlyHelpVersionSeen,AudioOnlyHelpInvocation::Manual);return 0;}
        if (LOWORD(wParam) == IDC_SETTINGS_AUDIO &&
            HIWORD(wParam) == CBN_SELCHANGE) {
            RememberCurrentBufferChoice(state);
            PopulateSettingsBufferCombo(state);
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_AUDIO_OUTPUT &&
            HIWORD(wParam) == CBN_SELCHANGE) {
            if (state->probeThread.joinable()) state->probeThread.join();
            state->probeReady.store(false, std::memory_order_release);
            UpdateAudioClient3Status(state);
            const std::wstring endpointId = SelectedAudioEndpointId(state);
            state->probeThread = std::thread([state, hwnd, endpointId]() {
                state->probe = ProbeAudioClient3Support(endpointId);
                state->probeReady.store(true, std::memory_order_release);
                PostMessageW(hwnd, WM_AUDIOCLIENT3_PROBE_COMPLETE, 0, 0);
            });
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_CAPTURE_DEVICE &&
            HIWORD(wParam) == CBN_SELCHANGE) {
            PopulatePixelFormatCombo(state);
            StartCaptureAudioProbe(state, hwnd);
            UpdateRunModeUi(state);
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_VIDEO &&
            HIWORD(wParam) == CBN_SELCHANGE) {
            PopulatePixelFormatCombo(state);
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_CAPTURE_AUDIO_DEVICE &&
            HIWORD(wParam) == CBN_SELCHANGE) {
            UpdateCaptureAudioSelectionUi(state);
            UpdateRunModeUi(state);
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_PIXEL &&
            HIWORD(wParam) == BN_CLICKED) {
            LayoutSettingsControls(state, GetDpiForWindow(hwnd));
            UpdateScalingControlVisibility(state);
            UpdateWindowBehaviorVisibility(state);
            RedrawWindow(hwnd, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN |
                             RDW_UPDATENOW);
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_RELATIVE_SIZE &&
            HIWORD(wParam) == BN_CLICKED) {
            LayoutSettingsControls(state, GetDpiForWindow(hwnd));
            UpdateWindowBehaviorVisibility(state);
            RedrawWindow(hwnd, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN |
                             RDW_UPDATENOW);
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_ADVANCED_TOGGLE &&
            HIWORD(wParam) == BN_CLICKED) {
            state->showAdvanced = !state->showAdvanced;
            const UINT dpi = GetDpiForWindow(hwnd);
            LayoutSettingsControls(state, dpi);
            UpdateAdvancedControlVisibility(state);
            UpdateRunModeUi(state);
            const SIZE outer = SettingsDialogOuterSize(hwnd, dpi, state);
            SetWindowPos(hwnd, nullptr, 0, 0, outer.cx, outer.cy,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            UpdateCaptureAudioSelectionUi(state);
            RedrawWindow(hwnd, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN |
                             RDW_UPDATENOW);
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_PIXEL_FORMAT &&
            HIWORD(wParam) == CBN_SELCHANGE) {
            PopulateFrameRateCombo(state);
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_PRESENTATION_HELP &&
            HIWORD(wParam) == BN_CLICKED) {
            MessageBoxW(
                hwnd,
                SettingsHelpText(SettingsHelpTopic::Presentation),
                UI_TEXT(L"화면 표시 방식"), MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_VOLUME_BOOST_HELP &&
            HIWORD(wParam) == BN_CLICKED) {
            MessageBoxW(
                hwnd,
                SettingsHelpText(SettingsHelpTopic::VolumeBoost),
                UI_TEXT(L"100% 이상 볼륨 증폭"), MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_PCM_QUEUE_HELP &&
            HIWORD(wParam) == BN_CLICKED) {
            MessageBoxW(
                hwnd,
                SettingsHelpText(SettingsHelpTopic::PcmQueue),
                UI_TEXT(L"PCM 버퍼 목표"), MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_DRIFT_HELP &&
            HIWORD(wParam) == BN_CLICKED) {
            MessageBoxW(
                hwnd,
                SettingsHelpText(SettingsHelpTopic::Drift),
                UI_TEXT(L"클록 드리프트 보정"), MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_START) {
            FinishSettingsDialog(hwnd, state, true);
            return 0;
        }
        if (LOWORD(wParam) == IDC_SETTINGS_CANCEL) {
            FinishSettingsDialog(hwnd, state, false);
            return 0;
        }
        break;

    case WM_CLOSE:
        FinishSettingsDialog(hwnd, state, false);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool ShowSettingsDialog(HINSTANCE hInst, AppSettings& settings,
                        std::atomic<int>& volumePercent) {
    ActiveSettingsScope activeScope(settings, volumePercent);
    static const wchar_t kSettingsClass[] = L"LowLatencyCaptureViewerSettingsDialogClass";
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = SettingsWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = kSettingsClass;
        if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }
        registered = true;
    }

    SettingsDialogState state{};
    state.captureDevices = EnumerateCaptureDevices();
    state.captureAudioDevices = EnumerateCaptureAudioDevices();
    state.audioEndpoints = EnumerateAudioEndpoints();
    POINT cursor{};
    GetCursorPos(&cursor);
    const HMONITOR settingsMonitor = MonitorFromPoint(
        cursor, MONITOR_DEFAULTTOPRIMARY);
    state.currentMonitor = settingsMonitor;
    UINT settingsDpiX = GetDpiForSystem();
    UINT settingsDpiY = settingsDpiX;
    if (FAILED(GetDpiForMonitor(settingsMonitor, MDT_EFFECTIVE_DPI,
                                &settingsDpiX, &settingsDpiY))) {
        settingsDpiX = GetDpiForSystem();
    }
    const UINT settingsDpi = settingsDpiX;
    const DWORD settingsStyle = WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    const DWORD settingsExStyle = WS_EX_DLGMODALFRAME;
    RECT settingsRect{0, 0,
                      SettingsPixels(kSettingsClientWidthDip, settingsDpi),
                      SettingsPixels(SettingsClientHeightDip(&state), settingsDpi)};
    AdjustWindowRectExForDpi(&settingsRect, settingsStyle, FALSE,
                             settingsExStyle, settingsDpi);
    const SIZE settingsOuter{settingsRect.right - settingsRect.left,
                             settingsRect.bottom - settingsRect.top};
    MONITORINFO settingsMonitorInfo{sizeof(settingsMonitorInfo)};
    GetMonitorInfoW(settingsMonitor, &settingsMonitorInfo);
    state.initialVideoPreset = ActiveSettings().videoPreset;
    const RECT work = settingsMonitorInfo.rcWork;
    const int settingsX = work.left +
        ((work.right - work.left) - settingsOuter.cx) / 2;
    const int settingsY = work.top +
        ((work.bottom - work.top) - settingsOuter.cy) / 2;
        HWND hwnd = CreateWindowExW(
        settingsExStyle,
        kSettingsClass, UI_TEXT(L"Low Latency Capture Viewer 설정"),
        settingsStyle,
        settingsX, settingsY, settingsOuter.cx, settingsOuter.cy,
        nullptr, nullptr, hInst, &state);
    if (!hwnd) return false;

    SetForegroundWindow(hwnd);
    MSG msg{};
    while (IsWindow(hwnd)) {
        const BOOL result = GetMessageW(&msg, nullptr, 0, 0);
        if (result <= 0) break;
        if (msg.message == WM_MOUSEMOVE && state.tooltipWindow) {
            const HWND target = IsSettingsHelpControl(&state, msg.hwnd)
                ? msg.hwnd : state.activeTooltipTarget;
            if (target) {
                SendMessageW(hwnd,
                             IsSettingsHelpControl(&state, msg.hwnd)
                                 ? WM_SETTINGS_TOOLTIP_SHOW
                                 : WM_SETTINGS_TOOLTIP_HIDE,
                             reinterpret_cast<WPARAM>(target),
                             reinterpret_cast<LPARAM>(state.tooltipWindow));
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (state.probeThread.joinable()) state.probeThread.join();
    if (state.captureAudioProbeThread.joinable()) {
        state.captureAudioProbeThread.join();
    }
    for (HFONT font : state.uiFonts) DeleteObject(font);
    return state.accepted;
}
