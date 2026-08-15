#include "ui/AudioMixerWindow.h"

#include "ui/AudioMixerUiPolicy.h"
#include "ui/AudioOnlyHelp.h"

#include <commctrl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <span>

namespace {

constexpr wchar_t kClassName[] = L"LowLatencyCaptureViewerAudioMixerClass";
constexpr UINT_PTR kRefreshTimer = 1;
constexpr int kHelpVersion = 1;
enum ControlId : int {
    kMaster = 1001, kLeft = 1002, kRight = 1003, kMute = 1004,
    kChannelMode = 1005, kDiagnostics = 1006, kReset = 1007,
    kHelp = 1008, kSettings = 1009, kExit = 1010, kStatus = 1011,
};

struct State {
    AudioMixerRuntime* runtime = nullptr;
    HWND master = nullptr, left = nullptr, right = nullptr, mute = nullptr;
    HWND mode = nullptr, status = nullptr;
    bool diagnosticsVisible = false;
    bool minimized = false;
    UINT dpi = USER_DEFAULT_SCREEN_DPI;
    std::array<float, SpectrumSampleTap::kCapacity> samples{};
    std::array<float, kSpectrumBarCount> bars{};
};

int Scale(const State& state, int pixelsAt96Dpi) {
    return MulDiv(pixelsAt96Dpi, static_cast<int>(state.dpi), USER_DEFAULT_SCREEN_DPI);
}

State* WindowState(HWND hwnd) {
    return reinterpret_cast<State*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
}

void SetMixerEnabled(State& state, bool enabled) {
    state.runtime->spectrumTap.SetEnabled(enabled);
    state.runtime->meters.enabled.store(enabled, std::memory_order_release);
    if (!enabled) {
        state.runtime->meters.leftPeak.store(0, std::memory_order_relaxed);
        state.runtime->meters.rightPeak.store(0, std::memory_order_relaxed);
    }
}

void ApplyControls(State& state) {
    auto snapshot = state.runtime->controls.Load();
    snapshot.masterPercent = static_cast<int>(SendMessageW(state.master, TBM_GETPOS, 0, 0));
    snapshot.leftPercent = static_cast<int>(SendMessageW(state.left, TBM_GETPOS, 0, 0));
    snapshot.rightPercent = static_cast<int>(SendMessageW(state.right, TBM_GETPOS, 0, 0));
    snapshot.muted = SendMessageW(state.mute, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const int selected = static_cast<int>(SendMessageW(state.mode, CB_GETCURSEL, 0, 0));
    snapshot.channelMode = static_cast<AudioChannelMode>((std::clamp)(selected, 0, 4));
    state.runtime->settings.volumePercent = snapshot.masterPercent;
    state.runtime->settings.leftVolumePercent = snapshot.leftPercent;
    state.runtime->settings.rightVolumePercent = snapshot.rightPercent;
    state.runtime->settings.audioMuted = snapshot.muted;
    state.runtime->settings.channelMode = snapshot.channelMode;
    state.runtime->controls.Set(snapshot);
}

void Refresh(State& state, HWND hwnd) {
    if (!state.minimized) {
        const size_t count = state.runtime->spectrumTap.TakeLatest(state.samples);
        if (count) {
            const auto next = CalculateSpectrumBars(
                std::span<const float>(state.samples.data(), count), kSampleRate);
            for (size_t index = 0; index < state.bars.size(); ++index)
                state.bars[index] += (next[index] - state.bars[index]) * 0.35f;
        }
    }
    const auto latency = state.runtime->latencyStats.Snapshot();
    wchar_t text[1024]{};
    swprintf_s(text,
        L"입력: %s\r\n출력: %s\r\n"
        L"L/R peak: %u / %u   clipped: %llu\r\n"
        L"Tab: 실시간 진단%s\r\n"
        L"패킷 %u frames / %.2f ms · ring %u · resampler %u · padding %u/%u\r\n"
        L"앱 내부 추정 지연: current %.2f ms · min %.2f · max %.2f · avg %.2f · recent %.2f\r\n"
        L"underrun %llu · overrun %llu · late %llu · drift %+d ppm",
        state.runtime->captureAudioName.empty() ? L"선택 오디오 입력" : state.runtime->captureAudioName.c_str(),
        state.runtime->outputName.empty() ? L"Windows 기본 장치" : state.runtime->outputName.c_str(),
        state.runtime->meters.leftPeak.load(std::memory_order_relaxed),
        state.runtime->meters.rightPeak.load(std::memory_order_relaxed),
        static_cast<unsigned long long>(state.runtime->clippedFrames.load(std::memory_order_relaxed)),
        state.diagnosticsVisible ? L" (표시 중)" : L"",
        state.runtime->capturePacketFrames.load(std::memory_order_relaxed),
        state.runtime->captureIntervalUs.load(std::memory_order_relaxed) / 1000.0,
        state.runtime->ringFrames.load(std::memory_order_relaxed),
        state.runtime->resamplerFrames.load(std::memory_order_relaxed),
        state.runtime->wasapiPaddingFrames.load(std::memory_order_relaxed),
        state.runtime->actualBufferFrames.load(std::memory_order_relaxed),
        latency.currentUs / 1000.0, latency.minimumUs / 1000.0,
        latency.maximumUs / 1000.0, latency.averageUs / 1000.0,
        latency.recentAverageUs / 1000.0,
        static_cast<unsigned long long>(state.runtime->underruns.load(std::memory_order_relaxed)),
        static_cast<unsigned long long>(state.runtime->overruns.load(std::memory_order_relaxed)),
        static_cast<unsigned long long>(state.runtime->latePackets.load(std::memory_order_relaxed)),
        state.runtime->resamplePpm.load(std::memory_order_relaxed));
    SetWindowTextW(state.status, text);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void PaintSpectrum(State& state, HDC dc, const RECT& client) {
    const int left = 18, right = client.right - 18, top = state.diagnosticsVisible ? 345 : 215;
    const int bottom = top + 90;
    const int width = (right - left) / static_cast<int>(kSpectrumBarCount);
    HBRUSH brush = CreateSolidBrush(RGB(45, 185, 110));
    for (size_t index = 0; index < state.bars.size(); ++index) {
        const int height = static_cast<int>(std::lround(state.bars[index] * (bottom - top)));
        RECT bar{left + static_cast<int>(index) * width + 1, bottom - height,
                 left + static_cast<int>(index + 1) * width - 1, bottom};
        FillRect(dc, &bar, brush);
    }
    DeleteObject(brush);
    const RECT border{left, top, right, bottom};
    FrameRect(dc, &border, reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
}

LRESULT CALLBACK MixerProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    State* state = WindowState(hwnd);
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        state = new State{};
        state->runtime = static_cast<AudioMixerRuntime*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }
    switch (message) {
    case WM_CREATE: {
        const HINSTANCE instance = reinterpret_cast<LPCREATESTRUCTW>(lParam)->hInstance;
        state->dpi = GetDpiForWindow(hwnd);
        auto label = [&](const wchar_t* text, int x, int y, int width = 90) {
            CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE,
                            Scale(*state, x), Scale(*state, y), Scale(*state, width),
                            Scale(*state, 22), hwnd, nullptr, instance, nullptr);
        };
        auto slider = [&](int id, int x, int y, int value) {
            HWND control = CreateWindowExW(0, TRACKBAR_CLASSW, nullptr,
                WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS | WS_TABSTOP,
                Scale(*state, x), Scale(*state, y), Scale(*state, 250), Scale(*state, 30),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
            SendMessageW(control, TBM_SETRANGE, TRUE, MAKELPARAM(0, 200));
            SendMessageW(control, TBM_SETPOS, TRUE, value);
            return control;
        };
        label(L"전체", 18, 18); state->master = slider(kMaster, 95, 14, state->runtime->settings.volumePercent);
        label(L"왼쪽", 18, 52); state->left = slider(kLeft, 95, 48, state->runtime->settings.leftVolumePercent);
        label(L"오른쪽", 18, 86); state->right = slider(kRight, 95, 82, state->runtime->settings.rightVolumePercent);
        state->mute = CreateWindowExW(0, L"BUTTON", L"음소거", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            Scale(*state, 360), Scale(*state, 18), Scale(*state, 100), Scale(*state, 24), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kMute)), instance, nullptr);
        SendMessageW(state->mute, BM_SETCHECK, state->runtime->settings.audioMuted ? BST_CHECKED : BST_UNCHECKED, 0);
        state->mode = CreateWindowExW(0, L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
            Scale(*state, 360), Scale(*state, 52), Scale(*state, 150), Scale(*state, 150), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kChannelMode)), instance, nullptr);
        for (const wchar_t* item : {L"Stereo", L"Mono", L"Left to Both", L"Right to Both", L"Swap"})
            SendMessageW(state->mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item));
        SendMessageW(state->mode, CB_SETCURSEL, static_cast<int>(state->runtime->settings.channelMode), 0);
        CreateWindowExW(0, L"BUTTON", L"Tab: 진단", WS_CHILD | WS_VISIBLE,
            Scale(*state, 360), Scale(*state, 88), Scale(*state, 90), Scale(*state, 26), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kDiagnostics)), instance, nullptr);
        CreateWindowExW(0, L"BUTTON", L"통계 초기화", WS_CHILD | WS_VISIBLE,
            Scale(*state, 455), Scale(*state, 88), Scale(*state, 90), Scale(*state, 26), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kReset)), instance, nullptr);
        CreateWindowExW(0, L"BUTTON", L"도움말", WS_CHILD | WS_VISIBLE,
            Scale(*state, 360), Scale(*state, 122), Scale(*state, 70), Scale(*state, 26), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kHelp)), instance, nullptr);
        CreateWindowExW(0, L"BUTTON", L"설정", WS_CHILD | WS_VISIBLE,
            Scale(*state, 435), Scale(*state, 122), Scale(*state, 70), Scale(*state, 26), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kSettings)), instance, nullptr);
        CreateWindowExW(0, L"BUTTON", L"종료", WS_CHILD | WS_VISIBLE,
            Scale(*state, 510), Scale(*state, 122), Scale(*state, 70), Scale(*state, 26), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kExit)), instance, nullptr);
        state->status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT,
            Scale(*state, 18), Scale(*state, 315), Scale(*state, 560), Scale(*state, 150), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kStatus)), instance, nullptr);
        SetMixerEnabled(*state, true);
        SetTimer(hwnd, kRefreshTimer, 50, nullptr);
        return 0;
    }
    case WM_TIMER:
        if (wParam == kRefreshTimer) Refresh(*state, hwnd);
        return 0;
    case WM_HSCROLL:
        if (state) ApplyControls(*state);
        return 0;
    case WM_COMMAND:
        if (!state) break;
        switch (LOWORD(wParam)) {
        case kMute:
            if (HIWORD(wParam) == BN_CLICKED) ApplyControls(*state);
            return 0;
        case kChannelMode:
            if (HIWORD(wParam) == CBN_SELCHANGE) ApplyControls(*state);
            return 0;
        case kDiagnostics:
            state->diagnosticsVisible = !state->diagnosticsVisible;
            ShowWindow(state->status, state->diagnosticsVisible ? SW_SHOW : SW_HIDE);
            SetWindowPos(hwnd, nullptr, 0, 0, Scale(*state, 610), Scale(*state, state->diagnosticsVisible ? 510 : 315),
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        case kReset:
            state->runtime->latencyStats.RequestReset(GetTickCount64(), 2000);
            return 0;
        case kHelp:
            ShowAudioOnlyHelp(GetModuleHandleW(nullptr), hwnd, kHelpVersion,
                              state->runtime->settings.audioOnlyHelpVersionSeen);
            return 0;
        case kSettings:
            state->runtime->restartToSettings.store(true, std::memory_order_release);
            return 0;
        case kExit:
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_SIZE:
        if (state) {
            const bool minimized = wParam == SIZE_MINIMIZED;
            if (state->minimized != minimized) {
                state->minimized = minimized;
                SetMixerEnabled(*state, SpectrumEnabledForWindowState(minimized));
            }
        }
        return 0;
    case WM_DPICHANGED:
        if (state) {
            const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    case WM_KEYDOWN:
        if (state && wParam == VK_TAB) {
            SendMessageW(hwnd, WM_COMMAND, kDiagnostics, 0);
            return 0;
        }
        break;
    case WM_PAINT:
        if (state) {
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(hwnd, &paint);
            RECT client{}; GetClientRect(hwnd, &client);
            PaintSpectrum(*state, dc, client);
            EndPaint(hwnd, &paint);
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (state) {
            KillTimer(hwnd, kRefreshTimer);
            SetMixerEnabled(*state, false);
        }
        return 0;
    case WM_NCDESTROY:
        delete state;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

}  // namespace

HWND CreateAudioMixerWindow(HINSTANCE instance, AudioMixerRuntime& runtime) {
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = MixerProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    windowClass.lpszClassName = kClassName;
    RegisterClassW(&windowClass);
    const UINT dpi = GetDpiForSystem();
    HWND window = CreateWindowExW(0, kClassName, L"Low Latency Capture Viewer - Audio Mixer",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, MulDiv(610, dpi, USER_DEFAULT_SCREEN_DPI),
        MulDiv(315, dpi, USER_DEFAULT_SCREEN_DPI), nullptr, nullptr, instance, &runtime);
    if (window) { ShowWindow(window, SW_SHOW); UpdateWindow(window); }
    return window;
}

void DestroyAudioMixerWindow(HWND window) noexcept {
    if (window && IsWindow(window)) DestroyWindow(window);
}
