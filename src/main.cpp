/*
 * Low Latency Capture Viewer
 * Copyright (C) 2026 seria-aa
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

#include <windows.h>
#include <windowsx.h>
#include <dshow.h>
#include <dvdmedia.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include <d3d11.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <shellscalingapi.h>
#include <commctrl.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <algorithm>
#include <future>
#include <functional>
#include <cstdarg>
#include <unordered_map>

#include "app/AppTypes.h"
#include "app/Application.h"
#include "app/ApplicationState.h"
#include "config/AppPaths.h"
#include "config/AppSettings.h"
#include "config/SettingsStore.h"
#include "capture/DirectShowTypes.h"
#include "capture/DirectShowHelpers.h"
#include "capture/DeviceEnumerator.h"
#include "diagnostics/Logger.h"
#include "audio/DriftResampler.h"
#include "audio/PcmRingBuffer.h"
#include "audio/AudioEndpointEnumerator.h"
#include "audio/DefaultEndpointWatcher.h"
#include "audio/WasapiRenderer.h"
#include "capture/AudioCaptureCallback.h"
#include "capture/VideoCaptureCallback.h"
#include "capture/CaptureGraph.h"
#include "capture/CaptureGraphRuntime.h"
#include "video/LatestVideoFrame.h"
#include "video/VideoTypes.h"
#include "video/CompressedDecoder.h"
#include "video/VideoFormats.h"
#include "video/D3D11Renderer.h"
#include "ui/WindowSizing.h"
#include "ui/ViewerWindowState.h"
#include "ui/SettingsDialogState.h"
#include "ui/SettingsDialog.h"
#include "ui/ViewerWindow.h"

static ApplicationState g_app{};

bool IsEnglishUi() {
    if (g_app.settings.uiLanguage == UiLanguage::English) return true;
    if (g_app.settings.uiLanguage == UiLanguage::Korean) return false;
    wchar_t localeName[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(localeName, ARRAYSIZE(localeName)) > 0) {
        return _wcsnicmp(localeName, L"ko", 2) != 0;
    }
    return false;
}

const wchar_t* UiText(const wchar_t* korean) {
    if (!korean || !IsEnglishUi()) return korean;
    // The map is intentionally keyed by the existing Korean source strings.
    // This keeps settings files backward-compatible and lets the UI switch
    // language without a second executable or a runtime translation service.
    static const std::unordered_map<std::wstring, std::wstring> english = {
        {L"Windows 기본 장치", L"Windows default device"},
        {L"선택 장치 없음", L"No selected device"},
        {L" (기본)", L" (default)"},
        {L"선택한 출력 장치", L"Selected output device"},
        {L" (기본 추적)", L" (following default)"},
        {L"음량  %d%%", L"Volume  %d%%"},
        {L"%.2f ms (권장)", L"%.2f ms (recommended)"},
        {L"%.2f ms (최저)", L"%.2f ms (minimum)"},
        {L"%d ms (권장)", L"%d ms (recommended)"},
        {L"Shared 저지연 지원 확인 중…", L"Checking Shared low-latency support…"},
        {L"IAudioClient3 지원됨 · Shared %.2f–%.2f ms · 검사 %.1f ms", L"IAudioClient3 available · Shared %.2f–%.2f ms · probe %.1f ms"},
        {L"IAudioClient3 사용 불가 · 기본 Shared로 자동 전환 (0x%08X)", L"IAudioClient3 unavailable · using classic Shared (0x%08X)"},
        {L"지원 모드 없음: 다른 장치 또는 해상도를 선택하세요.", L"No supported mode: choose another device or resolution."},
        {L"자동 인식: ", L"Detected: "},
        {L"지원 프레임 없음", L"No supported frame rate"},
        {L"자동 선택 (권장 프레임)", L"Auto select (recommended frame rate)"},
        {L"지원 포맷 없음", L"No supported format"},
        {L"자동 선택 (NV12 우선 · 권장)", L"Auto select (NV12 first · recommended)"},
        {L"MJPEG (실험적 압축 호환)", L"MJPEG (experimental compressed compatibility)"},
        {L"오디오 출력 모드", L"Audio output mode"},
        {L"WASAPI Shared (호환성 우선 · 권장)", L"WASAPI Shared (compatibility · recommended)"},
        {L"WASAPI Exclusive (지연 최소화 · 장치 독점)", L"WASAPI Exclusive (minimum latency · exclusive device)"},
        {L"WASAPI 출력 장치", L"WASAPI output device"},
        {L"Windows 기본 출력 장치 따라가기 (권장)", L"Follow Windows default output (recommended)"},
        {L" (현재 기본)", L" (current default)"},
        {L"WASAPI 출력 버퍼", L"WASAPI output buffer"},
        {L"볼륨 HUD 위치", L"Volume HUD position"},
        {L"100% 이상 볼륨 증폭 허용 (최대 200%)", L"Allow volume boost above 100% (up to 200%)"},
        {L"▸ 고급 설정", L"▸ Advanced settings"},
        {L"⌄ 고급 설정 숨기기", L"⌄ Hide advanced settings"},
        {L"내부 오디오 확인 중…", L"Checking built-in audio…"},
        {L"영상 장치 내부 오디오 감지됨 · 자동 사용", L"Built-in audio detected · using automatically"},
        {L"별도 캡처 오디오 장치 선택", L"Select a separate capture audio device"},
        {L"내부 오디오 확인 불가 · 자동 선택", L"Built-in audio unavailable · automatic selection"},
        {L"좌측 상단 (기본)", L"Top-left (default)"},
        {L"우측 상단", L"Top-right"},
        {L"좌측 하단", L"Bottom-left"},
        {L"우측 하단", L"Bottom-right"},
        {L"클록 드리프트 보정", L"Clock-drift correction"},
        {L"끔 (원본 PCM · 음질 우선)", L"Off (unaltered PCM · quality first)"},
        {L"자동 리샘플링 (장시간 안정성 권장)", L"Automatic resampling (recommended for long sessions)"},
        {L"PCM 버퍼 목표", L"PCM buffer target"},
        {L"10 ms (최저 지연)", L"10 ms (minimum latency)"},
        {L"15 ms (저지연 목표)", L"15 ms (low-latency target)"},
        {L"20 ms (안정 권장)", L"20 ms (stable recommendation)"},
        {L"30 ms (안정성 우선)", L"30 ms (stability first)"},
        {L"백그라운드에서 자동 음소거", L"Mute automatically in background"},
        {L"화면 표시 방식", L"Presentation mode"},
        {L"저지연", L"Immediate"},
        {L"화면 확대 방식", L"Scaling mode"},
        {L"부드럽게", L"Smooth"},
        {L"선명하게", L"Sharp"},
        {L"캡처 장치", L"Capture device"},
        {L"자동 선택 (GC573 우선 · 권장)", L"Auto select (GC573 first · recommended)"},
        {L"캡처 오디오 장치", L"Capture audio device"},
        {L"직결 오디오 입력 확인됨: ", L"Direct capture audio available: "},
        {L"호환 변환 오디오 입력 확인됨: ", L"Compatible converted audio available: "},
        {L"지원하지 않는 오디오 입력: ", L"Unsupported capture audio: "},
        {L" (권장)", L" (recommended)"},
        {L" · 추가 대기 없음", L" · no added waiting"},
        {L"자동 선택 (영상 장치 오디오 우선 · 권장)", L"Auto select (video-device audio first · recommended)"},
        {L"같은 캡처 장치 오디오를 우선 사용하고, 없으면 이름이 일치하는 별도 입력을 찾습니다.", L"Uses audio on the video device first, then finds a separately exposed matching input."},
        {L" (실험적)", L" (experimental)"},
        {L"캡처 해상도", L"Capture resolution"},
        {L"픽셀 포맷", L"Pixel format"},
        {L"프레임", L"Frame rate"},
        {L"지원 모드 확인 중...", L"Checking supported modes..."},
        {L"Pixel-perfect (1:1 · 창 크기 고정)", L"Pixel-perfect (1:1 · fixed window size)"},
        {L"모니터 이동 시 상대적 창 크기 유지 (독립 옵션)", L"Keep relative window size when moving monitors (independent)"},
        {L"※ Pixel-perfect와 함께 켜면 모니터 이동 시 1:1이 깨질 수 있습니다.", L"※ With Pixel-perfect, moving monitors may break 1:1 scaling."},
        {L"제목 표시줄 숨기기 (borderless 창)", L"Hide title bar (borderless window)"},
        {L"창을 모니터 가장자리에 스냅 (권장)", L"Snap window to monitor edges (recommended)"},
        {L"진단 로그 파일 저장 (사용자 폴더)", L"Save diagnostic log (user folder)"},
        {L"진단 콘솔 창 표시", L"Show diagnostic console window"},
        {L"다음 실행부터 바로 시작", L"Start directly next time"},
        {L"저장된 설정으로 바로 실행 · Shift 실행 또는 F2로 설정 열기", L"Starts with saved settings · hold Shift at launch or press F2 for settings"},
        {L"언어 / Language", L"Language"},
        {L"Low Latency Capture Viewer 설정", L"Low Latency Capture Viewer Settings"},
        {L"시작", L"Start"},
        {L"취소", L"Cancel"},
        {L"없음", L"None"},
        {L"방금", L"just now"},
        {L"%llu초 전", L"%llu seconds ago"},
        {L"%llu분 %llu초 전", L"%llu minutes %llu seconds ago"},
        {L"%llu시간 %llu분 전", L"%llu hours %llu minutes ago"},
        {L"측정 대기 중", L"Waiting for measurement"},
        {L"측정 중", L"Measuring"},
        {L"워밍업 · 시작 5초 제외", L"Warm-up · first 5 seconds excluded"},
        {L"리샘플러 출력 부족 감지", L"Resampler output shortage detected"},
        {L"리샘플러 보정 한계 접근", L"Resampler correction limit approaching"},
        {L"리샘플러 정상 작동", L"Resampler operating normally"},
        {L"보정 작동 · 오류 원인 아래 확인", L"Correction active · see error cause below"},
        {L"안정 · 보정 불필요", L"Stable · correction unnecessary"},
        {L"관찰 중", L"Observing"},
        {L"초기 오류 · 더 관찰", L"Initial error · observe longer"},
        {L"현재 안정 · 경과 관찰", L"Currently stable · continue observing"},
        {L"입력 지터 · 보정보다 대기량", L"Input jitter · increase buffering before correction"},
        {L"반복 불균형 · 보정 권장", L"Repeated imbalance · correction recommended"},
        {L"드문 오류 · 끔 유지 가능", L"Rare errors · Off can be kept"},
        {L"최저 지연 · 오류 없음", L"Minimum latency · no errors"},
        {L"PCM 버퍼 여유 정상", L"PCM buffer headroom normal"},
        {L"현재 안정 · 과거 오류 있음", L"Currently stable · previous errors"},
        {L"PCM 버퍼 부족 가능", L"Possible PCM buffer shortage"},
        {L"PCM 버퍼 있음 · 리샘플러 확인", L"PCM buffer available · check resampler"},
        {L"캡처 패킷 지연 감지", L"Capture packet delay detected"},
        {L"백그라운드 음소거 중", L"Background mute active"},
        {L"PCM 연산 우회", L"PCM processing bypassed"},
        {L"음소거", L"Muted"},
        {L"PCM 감쇠 적용", L"PCM attenuation applied"},
        {L"PCM 증폭 적용", L"PCM boost applied"},
        {L"자동 리샘플링", L"Automatic resampling"},
        {L"끔 (원본 PCM)", L"Off (unaltered PCM)"},
        {L"Pixel-perfect 시작 · Monitor-relative 이동", L"Pixel-perfect start · monitor-relative move"},
        {L"Pixel-perfect (고정 크기)", L"Pixel-perfect (fixed size)"},
        {L"Scaled (비율 고정)", L"Scaled (fixed aspect ratio)"},
    };
    const auto it = english.find(korean);
    return it == english.end() ? korean : it->second.c_str();
}

#define UI_TEXT(text) UiText(text)

// 500 ms ring capacity. The program deliberately does NOT wait for this much
// data; it is only headroom. Old data is dropped if the producer overruns.
constexpr size_t kRingFrames = 48000 / 2;



// -----------------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------------

template<class T>
static void SafeRelease(T*& p) {
    if (p) { p->Release(); p = nullptr; }
}

#define fwprintf TeeFwprintf

static bool OsdTrackingActive() {
    return GetTickCount64() >=
        g_app.osdTrackingStartMs.load(std::memory_order_acquire);
}

bool AudioTrackingActive() {
    return GetTickCount64() >=
        g_app.audioTrackingStartMs.load(std::memory_order_acquire);
}

void SetActiveAudioOutputName(const std::wstring& name) {
    std::lock_guard<std::mutex> lock(g_app.activeAudioOutputMutex);
    g_app.activeAudioOutputName = name;
    g_app.overlayGeneration.fetch_add(1, std::memory_order_relaxed);
}

static std::wstring ActiveAudioOutputName() {
    if (g_app.activeWasapiRenderer) return g_app.activeWasapiRenderer->ActiveEndpointName();
    std::lock_guard<std::mutex> lock(g_app.activeAudioOutputMutex);
    return g_app.activeAudioOutputName;
}

const VideoPresetInfo& CurrentVideoPreset() {
    for (const auto& info : kVideoPresets) {
        if (info.preset == g_app.settings.videoPreset) return info;
    }
    return kVideoPresets[0];
}

static int RequestedVideoFrameRate() {
    return g_app.settings.videoFrameRate > 0
               ? g_app.settings.videoFrameRate
               : CurrentVideoPreset().framerate;
}

int RelativeScaleForMonitor(HMONITOR monitor) {
    MONITORINFO info{sizeof(info)};
    if (!monitor || !GetMonitorInfoW(monitor, &info)) return 0;
    const int monitorWidth = info.rcMonitor.right - info.rcMonitor.left;
    const int monitorHeight = info.rcMonitor.bottom - info.rcMonitor.top;
    if (monitorWidth <= 0 || monitorHeight <= 0) return 0;
    const auto& video = CurrentVideoPreset();
    const int widthScale = static_cast<int>(
        static_cast<int64_t>(video.width) * kRelativeScaleUnit /
        monitorWidth);
    const int heightScale = static_cast<int>(
        static_cast<int64_t>(video.height) * kRelativeScaleUnit /
        monitorHeight);
    return std::clamp((std::min)(widthScale, heightScale),
                      kRelativeScaleUnit / 4, kRelativeScaleUnit);
}


// Lock-protected PCM ring buffer.
// The callback copies only the delivered PCM packet and never blocks capture.
// -----------------------------------------------------------------------------



// -----------------------------------------------------------------------------
// Sample Grabber callback
// -----------------------------------------------------------------------------

// Audio capture callback is implemented in src/capture/AudioCaptureCallback.cpp.
// -----------------------------------------------------------------------------

// -----------------------------------------------------------------------------
// Direct video path: DirectShow NV12 -> latest frame -> D3D11 video processor
// -> DXGI flip-discard swapchain. No decoder or external player is involved.
// -----------------------------------------------------------------------------

// Experimental compressed compatibility path. DirectShow still owns device
// capture and supplies the newest compressed access unit; a synchronous Media
// Foundation decoder expands it to NV12 for the existing D3D11 renderer.
// Keeping only the newest sample before decode prevents application-side
// queues from accumulating when a decoder cannot keep up.
std::wstring BuildRuntimeOsdText(int outputWidth, int outputHeight);

// This runs only while the settings dialog is open. It enumerates the chosen
// DirectShow filter's advertised output pins without building or running a
// graph, so it cannot add capture-time latency or steady-state overhead.
InternalCaptureAudioProbe ProbeInternalCaptureAudio(
    const std::wstring& captureDeviceId) {
    InternalCaptureAudioProbe probe{};
    HRESULT initHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize = SUCCEEDED(initHr);
    if (initHr == RPC_E_CHANGED_MODE) initHr = S_OK;
    if (FAILED(initHr)) {
        probe.state = InternalCaptureAudioState::Unknown;
        probe.result = initHr;
        return probe;
    }

    IBaseFilter* capture = nullptr;
    IPin* audioPin = nullptr;
    HRESULT hr = FindCaptureFilter(captureDeviceId, &capture);
    if (SUCCEEDED(hr)) {
        hr = FindOutputPinByName(capture, kAudioPinName, &audioPin);
    }
    if (FAILED(hr) && capture) {
        hr = FindOutputPinByMajorType(capture, MEDIATYPE_Audio, &audioPin);
    }
    if (SUCCEEDED(hr) && audioPin) {
        probe.state = InternalCaptureAudioState::Available;
    } else if (hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) {
        probe.state = InternalCaptureAudioState::SeparateDeviceNeeded;
    } else {
        probe.state = InternalCaptureAudioState::Unknown;
    }
    probe.result = hr;
    SafeRelease(audioPin);
    SafeRelease(capture);
    if (uninitialize) CoUninitialize();
    return probe;
}

static void UpdateConfiguredVideoTitle(HWND videoHost, int configuredFps) {
    HWND root = GetAncestor(videoHost, GA_ROOT);
    if (!root) return;
    const auto& video = CurrentVideoPreset();
    const wchar_t* audioLabel =
        g_app.settings.audioMode == AudioMode::WasapiExclusive
            ? L"WASAPI Exclusive" : L"WASAPI Shared";
    const wchar_t* presentationLabel =
        g_app.settings.presentationMode == PresentationMode::VSync
            ? L"VSync" : L"Immediate";
    const auto configuredFormat = static_cast<VideoPixelFormat>(
        g_app.activePixelFormat.load(std::memory_order_acquire));
    wchar_t title[512]{};
    const int requestedFps = RequestedVideoFrameRate();
    if (configuredFps == requestedFps) {
        swprintf_s(
            title,
            L"Low Latency Capture Viewer - %s - %dx%d @ %dfps %s - %s - %s",
            g_app.activeCaptureDeviceName.c_str(), video.width, video.height,
            configuredFps, PixelFormatName(configuredFormat), audioLabel,
            presentationLabel);
    } else {
        swprintf_s(
            title,
            L"Low Latency Capture Viewer - %s - %dx%d @ %dfps %s "
            L"(auto; requested %d) - %s - %s",
            g_app.activeCaptureDeviceName.c_str(), video.width, video.height,
            configuredFps, PixelFormatName(configuredFormat),
            requestedFps, audioLabel, presentationLabel);
    }
    SetWindowTextW(root, title);
}

// -----------------------------------------------------------------------------
// Startup settings dialog
// -----------------------------------------------------------------------------

// -----------------------------------------------------------------------------
// Win32 UI
// -----------------------------------------------------------------------------

static void FormatAudioErrorAge(uint64_t lastErrorMs, uint64_t nowMs,
                                wchar_t* output, size_t outputCount) {
    if (!output || outputCount == 0) return;
    if (!lastErrorMs || nowMs < lastErrorMs) {
        wcscpy_s(output, outputCount, UI_TEXT(L"없음"));
        return;
    }
    const uint64_t ageSeconds = (nowMs - lastErrorMs) / 1000;
    if (ageSeconds < 2) {
        wcscpy_s(output, outputCount, UI_TEXT(L"방금"));
    } else if (ageSeconds < 60) {
        swprintf_s(output, outputCount, UI_TEXT(L"%llu초 전"),
                   static_cast<unsigned long long>(ageSeconds));
    } else if (ageSeconds < 3600) {
        swprintf_s(output, outputCount, UI_TEXT(L"%llu분 %llu초 전"),
                   static_cast<unsigned long long>(ageSeconds / 60),
                   static_cast<unsigned long long>(ageSeconds % 60));
    } else {
        swprintf_s(output, outputCount, UI_TEXT(L"%llu시간 %llu분 전"),
                   static_cast<unsigned long long>(ageSeconds / 3600),
                   static_cast<unsigned long long>((ageSeconds / 60) % 60));
    }
}

std::wstring BuildRuntimeOsdText(int outputWidth, int outputHeight) {
    const auto& preset = CurrentVideoPreset();
    auto compactName = [](const std::wstring& value, size_t maximum) {
        if (value.size() <= maximum) return value;
        return value.substr(0, maximum > 1 ? maximum - 1 : 0) + L"…";
    };
    const std::wstring captureName = compactName(g_app.activeCaptureDeviceName, 34);
    const std::wstring outputName = compactName(ActiveAudioOutputName(), 26);
    const VideoPixelFormat activeFormat = static_cast<VideoPixelFormat>(
        g_app.activePixelFormat.load(std::memory_order_acquire));
    const bool compressedVideo = IsCompressedVideoFormat(activeFormat);
    const wchar_t* chromaText = compressedVideo
                                    ? L"decode→4:2:0"
                                    : activeFormat == VideoPixelFormat::Yuy2
                                          ? L"4:2:2" : L"4:2:0";
    const wchar_t* bitDepthText = compressedVideo
                                      ? L"compressed"
                                      : L"8-bit";
    const wchar_t* qualityText = compressedVideo
        ? (IsEnglishUi()
            ? L"Experimental compressed input · Media Foundation decode · NV12 D3D11 output"
            : L"실험적 압축 입력 · Media Foundation 디코드 · NV12 D3D11 출력")
        : IsEnglishUi()
        ? L"BT.709 · Limited range · D3D11 Video Processor"
        : L"BT.709 · Limited range · D3D11 Video Processor";
    const wchar_t* videoPath = compressedVideo
        ? L"DirectShow → Media Foundation → D3D11"
        : L"DirectShow → D3D11";
    const int configuredFps =
        g_app.videoConfiguredFps.load(std::memory_order_acquire) > 0
            ? g_app.videoConfiguredFps.load(std::memory_order_relaxed)
            : RequestedVideoFrameRate();
    const int64_t latencyUs =
        g_app.videoAppLatencyUs.load(std::memory_order_acquire);
    const UINT32 audioFrames =
        g_app.audioActualBufferFrames.load(std::memory_order_acquire);
    const UINT32 capturePacketFrames =
        g_app.audioCapturePacketFrames.load(std::memory_order_acquire);
    const int64_t captureIntervalUs =
        g_app.audioCaptureIntervalUs.load(std::memory_order_acquire);
    const UINT32 queuedFrames =
        g_app.audioRingFrames.load(std::memory_order_acquire) +
        g_app.audioResamplerFrames.load(std::memory_order_acquire);
    const UINT32 queueTargetFrames =
        g_app.audioQueueTargetFrames.load(std::memory_order_acquire);
    const UINT32 observedMinimumFrames =
        g_app.audioMinimumPreRenderFrames.load(std::memory_order_acquire);
    const UINT32 minimumPreRenderFrames =
        observedMinimumFrames == UINT32_MAX
            ? queuedFrames : observedMinimumFrames;
    const UINT32 paddingFrames =
        g_app.audioWasapiPaddingFrames.load(std::memory_order_acquire);
    const wchar_t* presentationText =
        g_app.settings.presentationMode == PresentationMode::VSync
            ? L"VSync"
            : g_app.videoTearing.load(std::memory_order_acquire)
                  ? UI_TEXT(L"저지연") : L"Immediate";
    wchar_t latencyText[64]{};
    if (latencyUs >= 0) {
        swprintf_s(latencyText, L"%.2f ms", latencyUs / 1000.0);
    } else {
        wcscpy_s(latencyText, UI_TEXT(L"측정 대기 중"));
    }

    const uint64_t underrunEvents =
        g_app.underruns.load(std::memory_order_relaxed);
    const uint64_t overrunEvents = g_app.ring.Overruns();
    const uint64_t underrunFrames =
        g_app.audioUnderrunFrames.load(std::memory_order_acquire);
    const uint64_t overrunFrames =
        g_app.audioOverrunFrames.load(std::memory_order_acquire);
    const uint64_t monitorStartMs =
        g_app.audioMonitorStartMs.load(std::memory_order_acquire);
    const uint64_t nowMs = GetTickCount64();
    const uint64_t elapsedMs = monitorStartMs && nowMs >= monitorStartMs
        ? nowMs - monitorStartMs : 0;
    const uint64_t lastErrorMs = (std::max)(
        g_app.audioLastUnderrunMs.load(std::memory_order_acquire),
        g_app.audioLastOverrunMs.load(std::memory_order_acquire));
    const uint64_t lastErrorAgeMs = lastErrorMs && nowMs >= lastErrorMs
        ? nowMs - lastErrorMs : UINT64_MAX;
    const uint64_t totalErrorEvents = underrunEvents + overrunEvents;
    const uint64_t latePacketUnderruns = (std::min)(
        g_app.audioLatePacketUnderruns.load(std::memory_order_acquire),
        underrunEvents);
    const uint64_t resamplerUnderruns = (std::min)(
        g_app.audioResamplerUnderruns.load(std::memory_order_acquire),
        underrunEvents - latePacketUnderruns);
    const uint64_t queueDepletionUnderruns =
        underrunEvents - latePacketUnderruns - resamplerUnderruns;
    const double elapsedSeconds = elapsedMs / 1000.0;
    const double eventRatePerHour = elapsedSeconds > 0.0
        ? totalErrorEvents * 3600.0 / elapsedSeconds : 0.0;
    const double imbalancePpm = elapsedSeconds > 0.0
        ? (static_cast<double>(underrunFrames) -
           static_cast<double>(overrunFrames)) * 1'000'000.0 /
              (elapsedSeconds * kSampleRate)
        : 0.0;
    wchar_t lastErrorText[64]{};
    FormatAudioErrorAge(lastErrorMs, nowMs, lastErrorText,
                        ARRAYSIZE(lastErrorText));

    const int activeCorrectionPpm =
        g_app.audioResamplePpm.load(std::memory_order_acquire);
    const bool trackingActive = AudioTrackingActive();
    const wchar_t* clockDiagnosis = trackingActive
        ? UI_TEXT(L"측정 중") : UI_TEXT(L"워밍업 · 시작 5초 제외");
    if (monitorStartMs) {
        if (g_app.settings.driftCorrection ==
            DriftCorrectionMode::Resample) {
            if (resamplerUnderruns > 0 &&
                lastErrorAgeMs <= 10 * 60 * 1000) {
                clockDiagnosis = UI_TEXT(L"리샘플러 출력 부족 감지");
            } else if (std::abs(activeCorrectionPpm) >= 950) {
                clockDiagnosis = UI_TEXT(L"리샘플러 보정 한계 접근");
            } else if (totalErrorEvents == 0 ||
                       lastErrorAgeMs > 10 * 60 * 1000) {
                clockDiagnosis = UI_TEXT(L"리샘플러 정상 작동");
            } else {
                clockDiagnosis = UI_TEXT(L"보정 작동 · 오류 원인 아래 확인");
            }
        } else if (totalErrorEvents == 0) {
            clockDiagnosis = elapsedMs >= 2 * 60 * 1000
                ? UI_TEXT(L"안정 · 보정 불필요") : UI_TEXT(L"관찰 중");
        } else if (elapsedMs < 2 * 60 * 1000) {
            clockDiagnosis = UI_TEXT(L"초기 오류 · 더 관찰");
        } else if (lastErrorAgeMs > 10 * 60 * 1000) {
            clockDiagnosis = UI_TEXT(L"현재 안정 · 경과 관찰");
        } else if (underrunEvents > 0 && overrunEvents == 0 &&
                   latePacketUnderruns == underrunEvents) {
            clockDiagnosis = UI_TEXT(L"입력 지터 · 보정보다 대기량");
        } else if (std::abs(imbalancePpm) >= 50.0 ||
                   eventRatePerHour >= 12.0) {
            clockDiagnosis = UI_TEXT(L"반복 불균형 · 보정 권장");
        } else {
            clockDiagnosis = UI_TEXT(L"드문 오류 · 끔 유지 가능");
        }
    }

    const wchar_t* queueDiagnosis = trackingActive
        ? UI_TEXT(L"측정 중") : UI_TEXT(L"워밍업 · 시작 5초 제외");
    if (monitorStartMs) {
        if (underrunEvents == 0) {
            queueDiagnosis = g_app.settings.pcmQueueTargetMs ==
                                     kLowestPcmQueueMs
                ? UI_TEXT(L"최저 지연 · 오류 없음") : UI_TEXT(L"PCM 버퍼 여유 정상");
        } else if (lastErrorAgeMs > 10 * 60 * 1000) {
            queueDiagnosis = UI_TEXT(L"현재 안정 · 과거 오류 있음");
        } else if (queueDepletionUnderruns > 0) {
            queueDiagnosis = UI_TEXT(L"PCM 버퍼 부족 가능");
        } else if (resamplerUnderruns > 0) {
            queueDiagnosis = UI_TEXT(L"PCM 버퍼 있음 · 리샘플러 확인");
        } else {
            queueDiagnosis = UI_TEXT(L"캡처 패킷 지연 감지");
        }
    }

    const int logicalVolume =
        g_app.volumePercent.load(std::memory_order_acquire);
    const bool backgroundMuted =
        g_app.backgroundAudioMuted.load(std::memory_order_acquire);
    const wchar_t* volumeProcessing = backgroundMuted
        ? UI_TEXT(L"백그라운드 음소거 중")
        : logicalVolume == 100
              ? UI_TEXT(L"PCM 연산 우회")
              : logicalVolume == 0 ? UI_TEXT(L"음소거")
              : logicalVolume > 100 ? UI_TEXT(L"PCM 증폭 적용")
              : UI_TEXT(L"PCM 감쇠 적용");

    const wchar_t* scaleText =
        g_app.settings.pixelPerfect && g_app.settings.relativeWindowSize
            ? UI_TEXT(L"Pixel-perfect 시작 · Monitor-relative 이동")
            : g_app.settings.pixelPerfect
                  ? UI_TEXT(L"Pixel-perfect (고정 크기)")
                  : g_app.settings.relativeWindowSize
                        ? L"Scaled · Monitor-relative" : UI_TEXT(L"Scaled (비율 고정)");
    const wchar_t* osdFormat = IsEnglishUi()
        ? L"Capture diagnostics                              [Tab close]\n"
          L"Path          %s · %s\n"
          L"Input         %d x %d @ %d fps · %s %s %s\n"
          L"Video quality %s\n"
          L"Display       %d x %d · %s · Flip-discard · %s\n"
          L"Actual FPS    Input %.1f · Present %.1f\n"
          L"App latency   %s  (not total HDMI latency)\n"
          L"Frames        Input %llu · Output %llu · Replaced %llu\n"
          L"Audio output  WASAPI %s · %s · buffer %.2f ms · padding %.2f ms\n"
          L"Capture audio packet %.2f ms · callback period %.2f ms\n"
          L"Clock drift   %s · applied %+d ppm · %s\n"
          L"PCM buffer    current %.2f ms · target %.2f ms (pre-render) · min %.2f ms\n"
          L"PCM diagnosis %s\n"
          L"Volume        %d%% · %s\n"
          L"Audio errors  underrun %llu / %.2f ms · overrun %llu / %.2f ms\n"
          L"Error causes  input delay %llu · PCM depletion %llu · resampler %llu\n"
          L"Error trend   %.1f/h · PCM imbalance %+.0f ppm (estimated) · last %s"
        : L"캡처 실시간 정보                              [Tab 닫기]\n"
          L"경로          %s · %s\n"
          L"입력          %d x %d @ %d fps · %s %s %s\n"
          L"영상 품질     %s\n"
          L"표시          %d x %d · %s · Flip-discard · %s\n"
          L"실제 FPS      입력 %.1f · Present %.1f\n"
          L"앱 처리 지연  %s  (총 HDMI 지연 아님)\n"
          L"프레임        입력 %llu · 출력 %llu · 최신화 건너뜀 %llu\n"
          L"오디오 출력   WASAPI %s · %s · 버퍼 %.2f ms · 점유 %.2f ms\n"
          L"캡처 오디오   입력 패킷 %.2f ms · 콜백 주기 %.2f ms\n"
          L"클록 보정     %s · 적용 %+d ppm · %s\n"
          L"PCM 버퍼      현재 %.2f ms · 목표 %.2f ms(렌더 전) · 최저 %.2f ms\n"
          L"PCM 버퍼 진단 %s\n"
          L"음량          %d%% · %s\n"
          L"오디오 오류   underrun %llu회 / %.2f ms · overrun %llu회 / %.2f ms\n"
          L"오류 원인     입력 지연 %llu회 · PCM 버퍼 소진 %llu회 · 리샘플러 %llu회\n"
          L"오류 추세     %.1f회/h · PCM 불균형 %+.0f ppm(추정) · 최근 %s";
    wchar_t text[2300]{};
    swprintf_s(
        text, osdFormat,
        captureName.c_str(), videoPath, preset.width, preset.height, configuredFps,
        PixelFormatName(activeFormat), bitDepthText, chromaText, qualityText,
        outputWidth,
        outputHeight,
        scaleText,
        presentationText,
        g_app.osdInputFps.load(std::memory_order_acquire),
        g_app.osdPresentFps.load(std::memory_order_acquire), latencyText,
        static_cast<unsigned long long>(
            g_app.videoCapturedFrames.load(std::memory_order_relaxed)),
        static_cast<unsigned long long>(
            g_app.videoPresentedFrames.load(std::memory_order_relaxed)),
        static_cast<unsigned long long>(
            g_app.videoReplacedFrames.load(std::memory_order_relaxed)),
        g_app.settings.audioMode == AudioMode::WasapiExclusive
            ? L"Exclusive" : L"Shared",
        outputName.c_str(),
        1000.0 * audioFrames / kSampleRate,
        1000.0 * paddingFrames / kSampleRate,
        1000.0 * capturePacketFrames / kSampleRate,
        captureIntervalUs / 1000.0,
        g_app.settings.driftCorrection == DriftCorrectionMode::Resample
            ? UI_TEXT(L"자동 리샘플링") : UI_TEXT(L"끔 (원본 PCM)"),
        activeCorrectionPpm, clockDiagnosis,
        1000.0 * queuedFrames / kSampleRate,
        1000.0 * queueTargetFrames / kSampleRate,
        1000.0 * minimumPreRenderFrames / kSampleRate,
        queueDiagnosis,
        logicalVolume, volumeProcessing,
        static_cast<unsigned long long>(underrunEvents),
        1000.0 * underrunFrames / kSampleRate,
        static_cast<unsigned long long>(overrunEvents),
        1000.0 * overrunFrames / kSampleRate,
        static_cast<unsigned long long>(latePacketUnderruns),
        static_cast<unsigned long long>(queueDepletionUnderruns),
        static_cast<unsigned long long>(resamplerUnderruns),
        eventRatePerHour, imbalancePpm, lastErrorText);
    return text;
}



static void UpdateOsdRates() {
    static uint64_t previousCaptured = 0;
    static uint64_t previousPresented = 0;
    static auto previousTime = std::chrono::steady_clock::now();
    static bool trackingStarted = false;
    const auto now = std::chrono::steady_clock::now();
    const double seconds =
        std::chrono::duration<double>(now - previousTime).count();
    if (seconds <= 0.0) return;
    const uint64_t captured =
        g_app.videoCapturedFrames.load(std::memory_order_relaxed);
    const uint64_t presented =
        g_app.videoPresentedFrames.load(std::memory_order_relaxed);
    if (!OsdTrackingActive()) {
        trackingStarted = false;
        previousCaptured = captured;
        previousPresented = presented;
        previousTime = now;
        g_app.osdInputFps.store(0.0, std::memory_order_release);
        g_app.osdPresentFps.store(0.0, std::memory_order_release);
        return;
    }
    if (!trackingStarted) {
        trackingStarted = true;
        previousCaptured = captured;
        previousPresented = presented;
        previousTime = now;
        return;
    }
    g_app.osdInputFps.store((captured - previousCaptured) / seconds,
                        std::memory_order_release);
    g_app.osdPresentFps.store((presented - previousPresented) / seconds,
                          std::memory_order_release);
    previousCaptured = captured;
    previousPresented = presented;
    previousTime = now;
}

static void ToggleRuntimeOsd() {
    const bool visible = !g_app.osdVisible.load(std::memory_order_acquire);
    g_app.osdVisible.store(visible, std::memory_order_release);
    g_app.overlayGeneration.fetch_add(1, std::memory_order_relaxed);
}

bool AdjustVolumeFromWheel(HWND root, WPARAM wParam, LPARAM lParam) {
    const POINT screenPoint{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    HWND hovered = WindowFromPoint(screenPoint);
    if (!hovered || GetAncestor(hovered, GA_ROOT) != root) return false;

    static int wheelRemainder = 0;
    wheelRemainder += GET_WHEEL_DELTA_WPARAM(wParam);
    const int steps = wheelRemainder / WHEEL_DELTA;
    wheelRemainder %= WHEEL_DELTA;
    if (steps == 0) return true;

    const int current = g_app.volumePercent.load(std::memory_order_acquire);
    const int maximum = g_app.settings.allowVolumeBoost
        ? kMaximumVolumePercent : 100;
    const int adjusted = std::clamp(current + steps * 5, 0, maximum);
    g_app.volumePercent.store(adjusted, std::memory_order_release);
    if (g_app.activeWasapiRenderer) g_app.activeWasapiRenderer->SetVolume(adjusted);
    g_app.settings.volumePercent = adjusted;
    g_app.transientHudContent.store(TransientHudContent::Volume,
                                    std::memory_order_release);
    g_app.volumeHudUntilMs.store(GetTickCount64() + 1200,
                             std::memory_order_release);
    g_app.overlayGeneration.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void UpdateBackgroundAudioMute(bool appActive) {
    const bool mute = g_app.settings.muteWhenBackground && !appActive;
    const bool previous = g_app.backgroundAudioMuted.exchange(
        mute, std::memory_order_acq_rel);
    if (g_app.activeWasapiRenderer) g_app.activeWasapiRenderer->SetBackgroundMuted(mute);
    if (previous == mute) return;
    fwprintf(stderr, L"[audio] background auto-mute: %s\n",
             mute ? L"on" : L"off");
    g_app.overlayGeneration.fetch_add(1, std::memory_order_relaxed);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        g_app.videoHost = CreateWindowExW(
            0, L"STATIC", nullptr,
            WS_CHILD | WS_VISIBLE | SS_BLACKRECT,
            0, 0, 100, 100,
            hwnd, nullptr,
            reinterpret_cast<LPCREATESTRUCTW>(lParam)->hInstance,
            nullptr);
        if (g_app.videoHost) {
            SetWindowSubclass(g_app.videoHost, VideoHostSubclassProc, 1, 0);
        }
        SetTimer(hwnd, 1, 500, nullptr);
        return 0;

    case WM_SIZE:
        if (g_app.videoHost) {
            MoveWindow(g_app.videoHost, 0, 0, LOWORD(lParam), HIWORD(lParam), TRUE);
        }
        return 0;

    case WM_SIZING:
        if (lParam && !g_app.viewerWindow.fullscreen && !g_app.settings.pixelPerfect) {
            g_app.viewerWindow.manualResizeInProgress = true;
            ConstrainWindowRectToVideoAspect(
                hwnd, *reinterpret_cast<RECT*>(lParam),
                static_cast<UINT>(wParam));
            return TRUE;
        }
        break;

    case WM_TIMER:
        if (wParam == 1) {
            UpdateOsdRates();
            g_app.overlayGeneration.fetch_add(1, std::memory_order_relaxed);
            return 0;
        }
        break;

    case WM_ACTIVATEAPP:
        UpdateBackgroundAudioMute(wParam != FALSE);
        return 0;

    case WM_GETDPISCALEDSIZE:
        if ((g_app.settings.pixelPerfect || g_app.settings.relativeWindowSize) &&
            !g_app.viewerWindow.fullscreen && lParam) {
            const UINT pendingDpi = static_cast<UINT>(wParam);
            POINT cursor{};
            GetCursorPos(&cursor);
            const HMONITOR targetMonitor =
                MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
            const SIZE desired = DesiredWindowOuterSize(
                hwnd, targetMonitor, pendingDpi);
            *reinterpret_cast<SIZE*>(lParam) = desired;
            fwprintf(stderr,
                     L"[video] DPI preflight: %u dpi -> outer %ld x %ld\n",
                     pendingDpi, desired.cx, desired.cy);
            return TRUE;
        }
        break;

    case WM_DPICHANGED:
        if ((g_app.settings.pixelPerfect || g_app.settings.relativeWindowSize) &&
            !g_app.viewerWindow.fullscreen) {
            const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
            fwprintf(stderr,
                     L"[video] DPI changed: %u dpi, suggested outer %ld x %ld\n",
                     LOWORD(wParam), suggested->right - suggested->left,
                     suggested->bottom - suggested->top);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        break;

    case WM_ENTERSIZEMOVE:
        ResetWindowSnapState();
        g_app.viewerWindow.manualResizeInProgress = false;
        g_app.viewerWindow.relativeMoveMonitor =
            MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        return 0;

    case WM_MOVING:
        if (lParam) {
            POINT cursor{};
            if (GetCursorPos(&cursor)) {
                const HMONITOR monitor = MonitorFromPoint(
                    cursor, MONITOR_DEFAULTTONEAREST);
                ApplyRelativeSizeForMonitor(
                    hwnd, monitor, cursor,
                    *reinterpret_cast<RECT*>(lParam));
            }
            ApplyWindowEdgeSnap(hwnd, *reinterpret_cast<RECT*>(lParam));
            return TRUE;
        }
        break;

    case WM_EXITSIZEMOVE:
        ResetWindowSnapState();
        g_app.viewerWindow.relativeMoveMonitor = nullptr;
        if (g_app.viewerWindow.manualResizeInProgress) {
            RememberRelativeScaleFromWindow(hwnd);
        }
        g_app.viewerWindow.manualResizeInProgress = false;
        NormalizeWindowSize(hwnd, true);
        return 0;

    case WM_NCHITTEST:
        if (g_app.settings.borderlessWindow && !g_app.viewerWindow.fullscreen) {
            return BorderlessHitTest(hwnd, lParam);
        }
        break;

    case WM_KEYDOWN:
        if (wParam == VK_F2) {
            SendMessageW(hwnd, WM_OPEN_SETTINGS, 0, 0);
            return 0;
        }
        if (wParam == VK_TAB) {
            ToggleRuntimeOsd();
            return 0;
        }
        if (wParam == VK_F11) {
            ToggleFullscreen(hwnd);
            return 0;
        }
        if (wParam == VK_F5) {
            SendMessageW(hwnd, WM_RESTORE_ONE_TO_ONE, 0, 0);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            if (g_app.viewerWindow.fullscreen && !g_app.viewerWindow.autoFullscreen) {
                ToggleFullscreen(hwnd);
            } else {
                if (g_app.viewerWindow.fullscreen) ShowCursor(TRUE);
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }
            return 0;
        }
        break;

    case WM_MOUSEWHEEL:
        if (AdjustVolumeFromWheel(hwnd, wParam, lParam)) return 0;
        break;

    case WM_TOGGLE_RUNTIME_OSD:
        ToggleRuntimeOsd();
        return 0;

    case WM_OPEN_SETTINGS:
        // The capture graph and WASAPI renderer are rebuilt only after this
        // window has closed and their threads have joined.
        g_app.restartToSettings.store(true, std::memory_order_release);
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return 0;

    case WM_RESTORE_ONE_TO_ONE:
        RestoreOneToOneWindow(hwnd);
        return 0;

    case WM_CLOSE:
        PersistWindowPosition(hwnd);
        g_app.viewerWindow.windowPositionPersisted = true;
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        KillTimer(hwnd, 1);
        if (!g_app.viewerWindow.windowPositionPersisted) PersistWindowPosition(hwnd);
        g_app.settings.volumePercent =
            g_app.volumePercent.load(std::memory_order_acquire);
        SaveSettings(g_app.settings);
        g_app.running.store(false);
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void RelaunchWithSettings() {
    wchar_t executable[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, executable,
                                             ARRAYSIZE(executable));
    if (!length || length >= ARRAYSIZE(executable)) return;

    std::wstring commandLine = L"\"";
    commandLine += executable;
    commandLine += L"\" --force-settings";
    std::vector<wchar_t> mutableCommand(commandLine.begin(),
                                        commandLine.end());
    mutableCommand.push_back(L'\0');
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr,
                       FALSE, 0, nullptr, nullptr, &startup, &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR commandLine,
                     int show) {
    CaptureGraphRuntime captureRuntime{
        g_app.settings, g_app.ring, g_app.running, g_app.captureAudioAvailable,
        g_app.captureFailureHr, g_app.directVideoActive, g_app.osdVisible,
        g_app.overlayGeneration, g_app.overlayRenderedFrames, g_app.volumeHudUntilMs,
        g_app.transientHudContent, g_app.fullscreen, g_app.outputConfigurationGeneration,
        g_app.volumePercent, g_app.activePixelFormat, g_app.videoStride,
        g_app.videoConfiguredFps, g_app.videoTearing, g_app.videoAppLatencyUs,
        g_app.videoCapturedFrames, g_app.videoPresentedFrames, g_app.videoReplacedFrames,
        g_app.audioCapturePacketFrames, g_app.audioCaptureIntervalUs,
        g_app.audioCaptureIntervalTotalUs, g_app.audioCaptureCallbacks,
        g_app.audioCaptureFrames, g_app.audioMonitorStartMs,
        g_app.audioLastCaptureCallbackMs, g_app.audioTrackingStartMs,
        g_app.audioCaptureAllocatorFrames, g_app.audioCaptureAllocatorBuffers,
        g_app.activeCaptureDeviceName, g_app.activeCaptureAudioDeviceName,
        &CurrentVideoPreset, &RequestedVideoFrameRate,
        &UpdateConfiguredVideoTitle, &OsdTrackingActive,
        &BuildRuntimeOsdText, &IsEnglishUi};
    ApplicationRuntime runtime{
        captureRuntime, g_app.restartToSettings, g_app.osdTrackingStartMs,
        g_app.audioActualBufferFrames, g_app.audioWasapiPaddingFrames,
        g_app.audioRingFrames, g_app.audioResamplerFrames,
        g_app.audioMinimumPreRenderFrames, g_app.audioQueueTargetFrames,
        g_app.audioResamplePpm, g_app.audioResampledOutputFrames,
        g_app.audioUnderrunFrames, g_app.audioOverrunFrames, g_app.audioLastUnderrunMs,
        g_app.audioLatePacketUnderruns, g_app.audioResamplerUnderruns,
        g_app.defaultAudioEndpointGeneration, g_app.underruns,
        g_app.audioMixControls, g_app.audioClippedFrames, g_app.audioLatencyStats,
        g_app.audioMeters,
        g_app.activeWasapiRenderer, g_app.videoHost, g_app.viewerWindow,
        g_app.fullscreen, g_app.outputConfigurationGeneration, g_app.transientHudContent,
        g_app.audioOnlyStopEvent};
    return RunApplication(hInst, commandLine, show, runtime);
}
