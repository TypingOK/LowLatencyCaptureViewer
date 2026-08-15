#include "app/Application.h"
#include "app/AppTypes.h"
#include "app/ApplicationPolicy.h"
#include "audio/WasapiRenderer.h"
#include "capture/CaptureGraphRuntime.h"
#include "capture/AudioOnlyCaptureGraph.h"
#include "config/AppPaths.h"
#include "config/SettingsStore.h"
#include "diagnostics/Logger.h"
#include "ui/SettingsDialog.h"
#include "ui/AudioMixerWindow.h"
#include "ui/AudioMixerUiPolicy.h"
#include "ui/AudioOnlyHelp.h"
#include "ui/ViewerWindow.h"
#include "ui/WindowSizing.h"
#include "video/VideoTypes.h"
#include "audio/AudioEndpointEnumerator.h"

#include <commctrl.h>
#include <cstdio>
#include <cwchar>
#include <shellscalingapi.h>
#include <thread>

bool IsEnglishUi();
const wchar_t* UiText(const wchar_t* korean);
void SetActiveAudioOutputName(const std::wstring& name);
void UpdateBackgroundAudioMute(bool appActive);
void RelaunchWithSettings();
bool AdjustVolumeFromWheel(HWND root, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

#define fwprintf TeeFwprintf
#define UI_TEXT(text) UiText(text)

static constexpr uint64_t kOsdTrackingWarmupMs = 2000;
static constexpr uint64_t kAudioTrackingWarmupMs = 5000;

namespace {
class ActiveWasapiRendererScope {
public:
    ActiveWasapiRendererScope(WasapiRenderer*& slot, WasapiRenderer& renderer)
        : slot_(slot) {
        slot_ = &renderer;
    }
    ~ActiveWasapiRendererScope() { slot_ = nullptr; }
    ActiveWasapiRendererScope(const ActiveWasapiRendererScope&) = delete;
    ActiveWasapiRendererScope& operator=(const ActiveWasapiRendererScope&) = delete;
private:
    WasapiRenderer*& slot_;
};

int RunAudioMixerSmoke(HINSTANCE instance, ApplicationRuntime& runtime) {
    const std::wstring smokeLogPath =
        AppDirectory() + L"\\audio-mixer-smoke-test.log";
    FILE* smokeLog = nullptr;
    _wfopen_s(&smokeLog, smokeLogPath.c_str(), L"w");
    if (!smokeLog) return 1;
    {
        fwprintf(smokeLog, L"mode=audio-mixer-ui-only\n");
        fwprintf(smokeLog, L"capture-graph=not-created\nvideo-pin=not-created\n");
        fwprintf(smokeLog, L"d3d11=not-created\nswapchain=not-created\n");
        fflush(smokeLog);
    }
    runtime.capture.settings.runMode = RunMode::AudioOnly;
    runtime.capture.settings.audioOnlyHelpVersionSeen = 1;
    runtime.audioMixControls.Set({100, 100, 100, AudioChannelMode::Stereo, false});
    AudioMixerRuntime mixer{
        runtime.capture.settings, runtime.audioMixControls, runtime.spectrumTap,
        runtime.audioMeters, runtime.audioLatencyStats, runtime.capture.running,
        runtime.restartToSettings, runtime.capture.audioCapturePacketFrames,
        runtime.capture.audioCaptureIntervalUs, runtime.audioRingFrames,
        runtime.audioResamplerFrames, runtime.audioWasapiPaddingFrames,
        runtime.audioActualBufferFrames, runtime.audioResamplePpm,
        runtime.underruns, runtime.audioOverrunFrames,
        runtime.audioLatePacketUnderruns, runtime.audioClippedFrames,
        L"Synthetic 48 kHz / 16-bit / stereo PCM", L"Synthetic WASAPI output",nullptr};
    HWND window = CreateAudioMixerWindow(instance, mixer);
    if (!window) {
        fwprintf(smokeLog, L"result=create-window-failed\n");
        fclose(smokeLog);
        return 1;
    }
    const uint64_t start = GetTickCount64();
    runtime.audioLatencyStats.RequestReset(start, 0);
    MSG message{};
    while (runtime.capture.running.load(std::memory_order_acquire) &&
           IsWindow(window) && GetTickCount64() - start < 10'000) {
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                runtime.capture.running.store(false, std::memory_order_release);
                break;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        const uint64_t elapsed = GetTickCount64() - start;
        runtime.capture.audioCapturePacketFrames.store(960, std::memory_order_relaxed);
        runtime.capture.audioCaptureIntervalUs.store(20'000, std::memory_order_relaxed);
        runtime.audioRingFrames.store(480 + static_cast<UINT32>((elapsed / 50) % 240), std::memory_order_relaxed);
        runtime.audioWasapiPaddingFrames.store(240, std::memory_order_relaxed);
        runtime.audioActualBufferFrames.store(480, std::memory_order_relaxed);
        runtime.audioResamplePpm.store(static_cast<int>((elapsed / 100) % 20) - 10, std::memory_order_relaxed);
        runtime.audioMeters.leftPeak.store(static_cast<uint16_t>(8000 + elapsed % 16000), std::memory_order_relaxed);
        runtime.audioMeters.rightPeak.store(static_cast<uint16_t>(4000 + elapsed % 12000), std::memory_order_relaxed);
        runtime.audioClippedFrames.store(elapsed / 1000, std::memory_order_relaxed);
        runtime.audioLatencyStats.Observe(runtime.audioRingFrames.load(), 0, 240, GetTickCount64());
        const int16_t phase = static_cast<int16_t>(elapsed % 16000);
        const int16_t stereo[] = {phase, static_cast<int16_t>(-phase),
                                  static_cast<int16_t>(phase / 2),
                                  static_cast<int16_t>(-phase / 2)};
        runtime.spectrumTap.ObserveStereo(stereo, 2);
        if (runtime.restartToSettings.exchange(false, std::memory_order_acq_rel)) {
            fwprintf(smokeLog, L"settings-request=observed\n");
            break;
        }
        Sleep(10);
    }
    DestroyAudioMixerWindow(window);
    {
        fwprintf(smokeLog, L"synthetic-spectrum=generated\nsynthetic-meters=generated\n");
        fwprintf(smokeLog, L"ui-refresh-loop=completed\n");
        fwprintf(smokeLog, L"synthetic-latency-samples=%llu\nresult=success\n",
                 static_cast<unsigned long long>(runtime.audioLatencyStats.Snapshot().samples));
        fclose(smokeLog);
    }
    return 0;
}

void WriteAudioOnlySummary(ApplicationRuntime& r, WasapiRenderer& renderer,
                           const wchar_t* phase) {
    const auto latency=r.audioLatencyStats.Snapshot();
    fwprintf(stderr,L"[audio-only-summary] phase=%s input=%s output=%s packet=%u ring=%u padding=%u latency-current=%.2fms latency-min=%.2fms latency-max=%.2fms latency-avg=%.2fms underrun=%llu overrun=%llu late=%llu drift=%+dppm clipped=%llu\n",
        phase,r.capture.activeCaptureAudioDeviceName.c_str(),renderer.ActiveEndpointName().c_str(),
        r.capture.audioCapturePacketFrames.load(std::memory_order_relaxed),r.audioRingFrames.load(std::memory_order_relaxed),
        r.audioWasapiPaddingFrames.load(std::memory_order_relaxed),latency.currentUs/1000.,latency.minimumUs/1000.,latency.maximumUs/1000.,latency.averageUs/1000.,
        static_cast<unsigned long long>(r.underruns.load(std::memory_order_relaxed)),static_cast<unsigned long long>(r.audioOverrunFrames.load(std::memory_order_relaxed)),
        static_cast<unsigned long long>(r.audioLatePacketUnderruns.load(std::memory_order_relaxed)),r.audioResamplePpm.load(std::memory_order_relaxed),
        static_cast<unsigned long long>(r.audioClippedFrames.load(std::memory_order_relaxed)));
}

int RunAudioOnlyApplication(HINSTANCE instance, ApplicationRuntime& r,
                            WasapiRenderer& renderer) {
    constexpr int kHelpVersion=1;
    if(ShouldShowAudioOnlyHelp(r.capture.settings.runMode,r.capture.settings.audioOnlyHelpVersionSeen,kHelpVersion))
        ShowAudioOnlyHelp(instance,nullptr,kHelpVersion,r.capture.settings.audioOnlyHelpVersionSeen);
    if(!r.audioOnlyStopEvent.Ensure()){CloseSavedLog();return 1;}
    r.audioOnlyStopEvent.Reset();r.capture.running.store(true,std::memory_order_release);
    const auto pcmProbe=ProbeExactCapturePcm(r.capture.settings.captureDeviceId,
                                             r.capture.settings.captureAudioDeviceId);
    if(!pcmProbe.available){
        std::wstring message=L"오디오 입력을 시작할 수 없습니다.\n\n장치: ";
        message+=pcmProbe.deviceName.empty()?L"선택 장치":pcmProbe.deviceName;
        message+=L"\n필수 형식: 48 kHz / 16-bit / stereo PCM\n\n설정으로 돌아갑니다.";
        MessageBoxW(nullptr,message.c_str(),L"Low Latency Capture Viewer",MB_OK|MB_ICONERROR);
        CloseSavedLog();RelaunchWithSettings();return 1;
    }
    AssignAudioOnlyCaptureNames(!r.capture.settings.captureAudioDeviceId.empty(),
        pcmProbe.deviceName,r.capture.activeCaptureDeviceName,
        r.capture.activeCaptureAudioDeviceName);
    AudioMixerRuntime mixer{r.capture.settings,r.audioMixControls,r.spectrumTap,r.audioMeters,r.audioLatencyStats,r.capture.running,r.restartToSettings,
        r.capture.audioCapturePacketFrames,r.capture.audioCaptureIntervalUs,r.audioRingFrames,r.audioResamplerFrames,r.audioWasapiPaddingFrames,r.audioActualBufferFrames,
        r.audioResamplePpm,r.underruns,r.audioOverrunFrames,r.audioLatePacketUnderruns,r.audioClippedFrames,r.capture.activeCaptureAudioDeviceName,renderer.ActiveEndpointName(),&renderer};
    HWND window=CreateAudioMixerWindow(instance,mixer);if(!window){CloseSavedLog();return 1;}
    if(!renderer.Start(r.capture.settings)){MessageBoxW(window,L"WASAPI 오디오 출력을 시작하지 못했습니다.",L"Low Latency Capture Viewer",MB_OK|MB_ICONERROR);DestroyAudioMixerWindow(window);CloseSavedLog();return 1;}
    const uint64_t now=GetTickCount64();r.capture.audioTrackingStartMs.store(now+kAudioTrackingWarmupMs,std::memory_order_release);
    AudioOnlyCaptureRuntime capture{r.capture.settings,r.capture.ring,{r.capture.audioCapturePacketFrames,r.capture.audioCaptureIntervalUs,r.capture.audioCaptureIntervalTotalUs,r.capture.audioCaptureCallbacks,r.capture.audioCaptureFrames,r.capture.audioMonitorStartMs,r.capture.audioLastCaptureCallbackMs},r.capture.audioTrackingStartMs,r.spectrumTap,r.audioOnlyStopEvent.get(),r.capture.activeCaptureDeviceName,r.capture.activeCaptureAudioDeviceName,r.capture.audioCaptureAllocatorFrames,r.capture.audioCaptureAllocatorBuffers};
    std::thread captureThread([&]{if(!RunAudioOnlyCapture(capture)){fwprintf(stderr,L"[audio-only] capture initialization failed; exact 48 kHz / 16-bit / stereo PCM is required.\n");MessageBoxW(window,L"오디오 캡처를 시작하지 못했습니다.\n\n48 kHz / 16-bit / stereo PCM 입력과 장치 연결 상태를 확인하세요.\n설정으로 돌아갑니다.",L"Low Latency Capture Viewer",MB_OK|MB_ICONERROR);r.restartToSettings.store(true,std::memory_order_release);PostMessageW(window,WM_CLOSE,0,0);}});
    uint64_t lastSummary=UINT64_MAX;MSG msg{};
    while(r.capture.running.load(std::memory_order_acquire)&&IsWindow(window)){
        const DWORD wait=MsgWaitForMultipleObjects(0,nullptr,FALSE,100,QS_ALLINPUT);
        if(wait==WAIT_OBJECT_0)while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){if(msg.message==WM_QUIT){r.capture.running.store(false);break;}TranslateMessage(&msg);DispatchMessageW(&msg);}
        const uint64_t tick=GetTickCount64();if(r.capture.settings.saveLog&&ShouldWriteAudioSummary(tick,lastSummary)){WriteAudioOnlySummary(r,renderer,L"periodic");lastSummary=tick;}
    }
    struct ShutdownContext { ApplicationRuntime& runtime; std::thread& capture; WasapiRenderer& wasapi; } shutdown{r,captureThread,renderer};
    StopAudioOnlyWorkers({&shutdown,
        [](void* value){static_cast<ShutdownContext*>(value)->runtime.audioOnlyStopEvent.Signal();},
        [](void* value){auto& thread=static_cast<ShutdownContext*>(value)->capture;if(thread.joinable())thread.join();},
        [](void* value){static_cast<ShutdownContext*>(value)->wasapi.Stop();}});
    if(r.capture.settings.saveLog)WriteAudioOnlySummary(r,renderer,L"final");
    DestroyAudioMixerWindow(window);SaveSettings(r.capture.settings);
    const bool reopen=r.restartToSettings.exchange(false,std::memory_order_acq_rel);CloseSavedLog();if(reopen)RelaunchWithSettings();return 0;
}
}

int RunApplication(HINSTANCE hInst, PCWSTR commandLine, int show,
                   ApplicationRuntime& runtime) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX commonControls{
        sizeof(commonControls), ICC_WIN95_CLASSES};
    InitCommonControlsEx(&commonControls);

    runtime.capture.settings = LoadSettings();
    InitializeViewerWindow(runtime.capture.settings, runtime.viewerWindow,
                           runtime.fullscreen, runtime.outputConfigurationGeneration,
                           runtime.transientHudContent, runtime.capture.volumeHudUntilMs,
                           runtime.capture.overlayGeneration);
    WasapiRenderer wasapiRenderer({
        runtime.capture.ring, runtime.audioActualBufferFrames, runtime.audioWasapiPaddingFrames,
        runtime.capture.audioCapturePacketFrames, runtime.audioRingFrames, runtime.audioResamplerFrames,
        runtime.audioMinimumPreRenderFrames, runtime.audioQueueTargetFrames,
        runtime.audioResamplePpm, runtime.audioResampledOutputFrames,
        runtime.audioUnderrunFrames, runtime.audioLastUnderrunMs,
        runtime.capture.audioLastCaptureCallbackMs, runtime.audioLatePacketUnderruns,
        runtime.audioResamplerUnderruns, runtime.defaultAudioEndpointGeneration,
        runtime.underruns, runtime.capture.audioTrackingStartMs, runtime.capture.overlayGeneration,
        runtime.audioLatencyStats, runtime.audioMixControls,
        runtime.audioClippedFrames, runtime.audioMeters});
    ActiveWasapiRendererScope activeRendererScope(
        runtime.activeWasapiRenderer, wasapiRenderer);
    const LaunchOptions launchOptions = ParseLaunchOptions(commandLine);
    const bool smokeTest = launchOptions.smokeTest;
    const bool longSmokeTest = launchOptions.longSmokeTest;
    const bool overlaySmokeTest = launchOptions.overlaySmokeTest;
    if (launchOptions.audioMixerSmokeTest) return RunAudioMixerSmoke(hInst, runtime);
    if (overlaySmokeTest) {
        runtime.capture.osdVisible.store(true, std::memory_order_release);
        runtime.capture.volumeHudUntilMs.store(GetTickCount64() + 20'000,
                                 std::memory_order_release);
        runtime.capture.overlayGeneration.fetch_add(1, std::memory_order_relaxed);
    }
    const bool shiftLaunch = !smokeTest &&
        (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool showStartupSettings = ShouldShowStartupSettings(
        launchOptions, shiftLaunch, runtime.capture.settings.skipStartupSettings);
    if (showStartupSettings &&
        !ShowSettingsDialog(hInst, runtime.capture.settings, runtime.capture.volumePercent)) return 0;
    runtime.capture.volumePercent.store(runtime.capture.settings.volumePercent, std::memory_order_release);
    runtime.audioMixControls.Set({runtime.capture.settings.volumePercent,
        runtime.capture.settings.leftVolumePercent, runtime.capture.settings.rightVolumePercent,
        runtime.capture.settings.channelMode, runtime.capture.settings.audioMuted});

    // Allocate a console for prototype diagnostics.
    const BOOL allocatedConsole = AllocConsole();
    if (allocatedConsole && !runtime.capture.settings.showDiagnosticConsole) {
        const HWND console = GetConsoleWindow();
        if (console) ShowWindow(console, SW_HIDE);
    }
    if (allocatedConsole && runtime.capture.settings.showDiagnosticConsole) {
        const HWND console = GetConsoleWindow();
        if (console) ShowWindow(console, SW_SHOW);
    }
    FILE* f = nullptr;
    if (smokeTest) {
        EnsureUserDataDirectory();
        CreateDirectoryW(LogDirectory().c_str(), nullptr);
        const std::wstring logPath = LogDirectory() + L"\\smoke-test.log";
        _wfreopen_s(&f, L"CONOUT$", L"w", stdout);
        FILE* logFile = nullptr;
        if (_wfreopen_s(&logFile, logPath.c_str(), L"w", stderr) != 0 ||
            !logFile) {
            // Keep diagnostics alive even when a restricted profile blocks
            // LocalAppData writes (for example, in a CI smoke-test runner).
            _wfreopen_s(&f, L"CONOUT$", L"w", stderr);
            fwprintf(stderr, L"[log] unable to open smoke-test log: %s\n",
                     logPath.c_str());
        }
    } else {
        _wfreopen_s(&f, L"CONOUT$", L"w", stdout);
        _wfreopen_s(&f, L"CONOUT$", L"w", stderr);
    }
    if (!smokeTest) OpenSavedLog(runtime.capture.settings.saveLog);
    const std::wstring initialAudioEndpointName = ConfiguredAudioEndpointName(
        runtime.capture.settings.audioOutputDeviceId, UI_TEXT(L"선택 장치 없음"),
        UI_TEXT(L" (기본)"), UI_TEXT(L"Windows 기본 장치"));
    SetActiveAudioOutputName(initialAudioEndpointName);
    wasapiRenderer.SetInitialEndpointName(initialAudioEndpointName);

    if (StartupSurfaceFor(runtime.capture.settings.runMode) ==
        StartupSurface::AudioMixer) {
        return RunAudioOnlyApplication(hInst, runtime, wasapiRenderer);
    }

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = L"LowLatencyCaptureViewerClass";

    if (!RegisterClassW(&wc)) {
        CloseSavedLog();
        return 1;
    }

    const auto& video = runtime.capture.currentVideoPreset();
    const wchar_t* audioLabel =
        runtime.capture.settings.audioMode == AudioMode::WasapiExclusive
            ? L"WASAPI Exclusive" : L"WASAPI Shared";
    wchar_t title[256]{};
    const wchar_t* videoLabel =
        runtime.capture.settings.presentationMode == PresentationMode::VSync
            ? L"Single Graph / Direct D3D11 / VSync"
            : L"Single Graph / Direct D3D11 / Tearing";
    swprintf_s(title,
               L"Low Latency Capture Viewer - %dx%d @ %dfps - %s - %s",
               video.width, video.height, runtime.capture.requestedVideoFrameRate(), audioLabel,
               videoLabel);

    const DWORD fixedWindowStyle =
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE;
    const DWORD windowStyle = runtime.capture.settings.borderlessWindow
                                  ? (WS_POPUP | WS_VISIBLE)
                                  : runtime.capture.settings.pixelPerfect
                                        ? fixedWindowStyle
                                        : (WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    constexpr DWORD windowExStyle = 0;
    const POINT initialMonitorPoint = runtime.capture.settings.hasWindowPosition
        ? POINT{runtime.capture.settings.windowX, runtime.capture.settings.windowY}
        : POINT{0, 0};
    const HMONITOR initialMonitor = MonitorFromPoint(
        initialMonitorPoint, MONITOR_DEFAULTTOPRIMARY);
    const SIZE initialClient = InitialClientPixelsForMonitor(initialMonitor);
    const UINT initialDpi = EffectiveMonitorDpi(initialMonitor, nullptr);
    const SIZE outerSize = OuterSizeForClientPixels(
        initialClient.cx, initialClient.cy, windowStyle, windowExStyle,
        initialDpi);
    if (runtime.capture.settings.relativeWindowSize) {
        fwprintf(stderr,
                 L"[video] monitor-relative scale: %.2f%%, initial client %ld x %ld\n",
                 100.0 * runtime.capture.settings.relativeWindowScalePpm /
                     kRelativeScaleUnit,
                 initialClient.cx, initialClient.cy);
    }
    POINT restoredOrigin{};
    const bool restoreOrigin =
        RestoredWindowOrigin(outerSize, restoredOrigin);

    HWND hwnd = CreateWindowExW(
        windowExStyle, wc.lpszClassName, title,
        windowStyle,
        restoreOrigin ? restoredOrigin.x : CW_USEDEFAULT,
        restoreOrigin ? restoredOrigin.y : CW_USEDEFAULT,
        outerSize.cx, outerSize.cy,
        nullptr, nullptr, hInst, nullptr);

    if (!hwnd) {
        CloseSavedLog();
        return 1;
    }
    NormalizeWindowSize(hwnd, true);
    RECT clientRect{};
    GetClientRect(hwnd, &clientRect);
    fwprintf(stderr, L"[video] window client area: %ld x %ld%s\n",
             clientRect.right - clientRect.left,
             clientRect.bottom - clientRect.top,
             runtime.capture.settings.pixelPerfect
                 ? L" (pixel-perfect)"
                 : runtime.capture.settings.relativeWindowSize
                       ? L" (monitor-relative)" : L"");
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);
    DWORD foregroundProcessId = 0;
    const HWND foregroundWindow = GetForegroundWindow();
    if (foregroundWindow) {
        GetWindowThreadProcessId(foregroundWindow, &foregroundProcessId);
    }
    UpdateBackgroundAudioMute(
        foregroundProcessId == GetCurrentProcessId());

    // Monitor-relative sizing deliberately restores the saved window ratio.
    // Do not let a coincidental capture/monitor resolution match replace that
    // restored size with startup fullscreen.
    MONITORINFO initialMonitorInfo{sizeof(initialMonitorInfo)};
    GetMonitorInfoW(initialMonitor, &initialMonitorInfo);
    const bool preserveSmallerRelativeWindow = runtime.capture.settings.relativeWindowSize &&
        (initialClient.cx != initialMonitorInfo.rcMonitor.right - initialMonitorInfo.rcMonitor.left ||
         initialClient.cy != initialMonitorInfo.rcMonitor.bottom - initialMonitorInfo.rcMonitor.top);
    if (!preserveSmallerRelativeWindow && SelectedResolutionMatchesMonitor(initialMonitor)) {
        fwprintf(stderr,
                 L"[video] selected resolution matches monitor; entering borderless fullscreen.\n");
        ToggleFullscreen(hwnd, true);
    }

    const uint64_t trackingStartMs = GetTickCount64();
    runtime.osdTrackingStartMs.store(trackingStartMs + kOsdTrackingWarmupMs,
                               std::memory_order_release);
    runtime.capture.audioTrackingStartMs.store(trackingStartMs + kAudioTrackingWarmupMs,
                                 std::memory_order_release);
    fwprintf(stderr,
             L"[osd] video statistics warmup: first %llu ms excluded.\n",
             static_cast<unsigned long long>(kOsdTrackingWarmupMs));
    fwprintf(stderr,
             L"[osd] audio diagnostics warmup: first %llu ms excluded.\n",
             static_cast<unsigned long long>(kAudioTrackingWarmupMs));

    // One DirectShow graph owns one selected capture-filter instance and both
    // its video and audio branches. WASAPI remains an independent consumer.
    if (!wasapiRenderer.Start(runtime.capture.settings)) {
        fwprintf(stderr, L"[audio] failed to start WASAPI renderer thread.\n");
    }
    CaptureGraphRuntime& captureRuntime = runtime.capture;
    std::thread unifiedCaptureThread(
        [hwnd, smokeTest, &captureRuntime, &runtime]() {
        if (!RunCaptureGraph(runtime.videoHost, captureRuntime) &&
            runtime.capture.running.load()) {
            fwprintf(stderr, L"[capture] single capture graph stopped.\n");
            if (!smokeTest) {
                const HRESULT failure =
                    runtime.capture.captureFailureHr.load(std::memory_order_acquire);
                const std::wstring failureText = HrText(failure);
                wchar_t message[768]{};
                const bool compressedRequested = IsCompressedVideoFormat(
                    runtime.capture.settings.pixelFormat);
                const wchar_t* failureFormat = compressedRequested
                    ? (IsEnglishUi()
                        ? L"Experimental compressed capture initialization failed.\n\n"
                          L"Error: 0x%08X  %s\n\n"
                          L"The selected device exposes a compressed %s stream, but "
                          L"Windows could not provide a compatible Media Foundation "
                          L"decoder or the device's compressed stream was not accepted.\n"
                          L"Close other capture applications, try the device's other "
                          L"compressed format or frame rate, and attach the diagnostic "
                          L"log when reporting the result. Raw NV12/YUY2 remains the "
                          L"recommended lowest-latency path."
                        : L"실험적 압축 캡처 초기화에 실패했습니다.\n\n"
                          L"오류: 0x%08X  %s\n\n"
                          L"선택한 장치가 %s 압축 스트림을 제공하지만, Windows에서 "
                          L"호환되는 Media Foundation 디코더를 찾지 못했거나 장치의 "
                          L"압축 스트림을 수락하지 못했습니다.\n"
                          L"다른 캡처 프로그램을 종료한 뒤, 장치의 다른 압축 포맷이나 "
                          L"프레임을 시도하고 결과를 제보할 때 진단 로그를 첨부해 주세요. "
                          L"최저 지연에는 기존 NV12/YUY2 원시 경로를 권장합니다.")
                    : IsEnglishUi()
                    ? L"Video capture initialization failed.\n\n"
                      L"Error: 0x%08X  %s\n\n"
                      L"The selected device may not provide the requested "
                      L"resolution/FPS/pixel format or a compatible 48 kHz "
                      L"stereo PCM capture-audio input.\n"
                      L"Close other apps that may be using the capture device "
                      L"(for example OBS or the vendor capture utility), then "
                      L"Try Auto pixel format, another resolution, or select "
                      L"a capture audio device. If logging "
                      L"is enabled, check the logs folder under LocalAppData."
                    : L"캡처 영상 초기화에 실패했습니다.\n\n"
                      L"오류: 0x%08X  %s\n\n"
                      L"선택한 장치가 지정한 해상도/FPS/픽셀 포맷 또는 "
                      L"호환되는 48 kHz 스테레오 PCM 캡처 오디오 입력을 "
                      L"제공하지 않을 수 있습니다.\n"
                      L"OBS 또는 제조사 캡처 프로그램처럼 캡처 장치를 사용 중인 "
                      L"다른 앱을 먼저 종료한 뒤, "
                      L"자동 픽셀 포맷, 다른 해상도 또는 캡처 오디오 장치를 "
                      L"선택해 다시 시도하고, "
                      L"로그 저장을 켠 경우 사용자 데이터 폴더의 logs를 확인해 주세요.";
                swprintf_s(
                    message,
                    failureFormat,
                    static_cast<unsigned int>(failure),
                    failureText.c_str(), PixelFormatName(runtime.capture.settings.pixelFormat));
                MessageBoxW(hwnd, message, L"Low Latency Capture Viewer",
                            MB_OK | MB_ICONERROR);
                runtime.restartToSettings.store(true, std::memory_order_release);
            }
            runtime.capture.running.store(false);
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
    });
    std::thread smokeTestStopper;
    if (smokeTest) {
        smokeTestStopper = std::thread([hwnd, longSmokeTest, &runtime]() {
            const int tenths = longSmokeTest ? 600 : 100;
            for (int i = 0; i < tenths && runtime.capture.running.load(); ++i) {
                Sleep(100);
            }
            if (runtime.capture.running.load()) PostMessageW(hwnd, WM_CLOSE, 0, 0);
        });
    }

    MSG m{};
    while (runtime.capture.running.load() && GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (m.message == WM_MOUSEWHEEL &&
            AdjustVolumeFromWheel(hwnd, m.wParam, m.lParam)) {
            continue;
        }
        // Keyboard focus can belong to the video-host child. Key messages do
        // not bubble to its parent, so intercept Tab at the thread message-loop
        // level and route one toggle command to the main window.
        if (m.message == WM_KEYDOWN && m.wParam == VK_TAB &&
            GetKeyState(VK_CONTROL) >= 0) {
            SendMessageW(hwnd, WM_TOGGLE_RUNTIME_OSD, 0, 0);
            continue;
        }
        if (m.message == WM_KEYDOWN && m.wParam == VK_F2) {
            SendMessageW(hwnd, WM_OPEN_SETTINGS, 0, 0);
            continue;
        }
        if (m.message == WM_KEYDOWN && m.wParam == VK_F5) {
            SendMessageW(hwnd, WM_RESTORE_ONE_TO_ONE, 0, 0);
            continue;
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }

    runtime.capture.running.store(false);

    wasapiRenderer.Stop();
    if (unifiedCaptureThread.joinable()) unifiedCaptureThread.join();
    if (smokeTestStopper.joinable()) smokeTestStopper.join();
    if (smokeTest) {
        fwprintf(stderr,
                 L"[smoke] captured=%llu presented=%llu replaced=%llu "
                 L"latest-app-latency=%.3f ms\n",
                 static_cast<unsigned long long>(
                     runtime.capture.videoCapturedFrames.load(std::memory_order_acquire)),
                 static_cast<unsigned long long>(
                     runtime.capture.videoPresentedFrames.load(std::memory_order_acquire)),
                 static_cast<unsigned long long>(
                     runtime.capture.videoReplacedFrames.load(std::memory_order_acquire)),
                 runtime.capture.videoAppLatencyUs.load(std::memory_order_acquire) / 1000.0);
        fwprintf(
            stderr,
            L"[smoke-audio] packet=%u frames/%.2f ms interval=%.2f ms "
            L"average-packet=%.2f ms average-interval=%.2f ms "
            L"ring=%.2f ms padding=%.2f ms correction=%+d ppm "
            L"underruns=%llu/%llu frames overruns=%llu/%llu frames\n",
            runtime.capture.audioCapturePacketFrames.load(std::memory_order_acquire),
            1000.0 * runtime.capture.audioCapturePacketFrames.load(
                         std::memory_order_relaxed) /
                kSampleRate,
            runtime.capture.audioCaptureIntervalUs.load(std::memory_order_acquire) / 1000.0,
            runtime.capture.audioCaptureCallbacks.load(std::memory_order_acquire) > 0
                ? 1000.0 * runtime.capture.audioCaptureFrames.load(
                               std::memory_order_acquire) /
                      runtime.capture.audioCaptureCallbacks.load(
                          std::memory_order_relaxed) /
                      kSampleRate
                : 0.0,
            runtime.capture.audioCaptureCallbacks.load(std::memory_order_acquire) > 1
                ? runtime.capture.audioCaptureIntervalTotalUs.load(
                      std::memory_order_acquire) /
                      1000.0 /
                      (runtime.capture.audioCaptureCallbacks.load(
                           std::memory_order_relaxed) - 1)
                : 0.0,
            1000.0 *
                (runtime.audioRingFrames.load(std::memory_order_acquire) +
                 runtime.audioResamplerFrames.load(std::memory_order_acquire)) /
                kSampleRate,
            1000.0 * runtime.audioWasapiPaddingFrames.load(
                         std::memory_order_acquire) /
                kSampleRate,
            runtime.audioResamplePpm.load(std::memory_order_acquire),
            static_cast<unsigned long long>(
                runtime.underruns.load(std::memory_order_acquire)),
            static_cast<unsigned long long>(
                runtime.audioUnderrunFrames.load(std::memory_order_acquire)),
            static_cast<unsigned long long>(
                runtime.capture.ring.Overruns()),
            static_cast<unsigned long long>(
                runtime.audioOverrunFrames.load(std::memory_order_acquire)));
        fwprintf(stderr, L"[smoke-overlay] rendered=%llu same-swapchain=%s\n",
                 static_cast<unsigned long long>(
                     runtime.capture.overlayRenderedFrames.load(
                         std::memory_order_acquire)),
                 runtime.capture.overlayRenderedFrames.load(std::memory_order_relaxed) > 0
                     ? L"yes" : L"hidden");
        fwprintf(stderr, L"[smoke-volume] final=%d%%\n",
                 runtime.capture.volumePercent.load(std::memory_order_acquire));
    }
    const bool restartToSettings =
        !smokeTest && runtime.restartToSettings.exchange(false,
                                                    std::memory_order_acq_rel);
    CloseSavedLog();
    if (restartToSettings) RelaunchWithSettings();
    return 0;
}
