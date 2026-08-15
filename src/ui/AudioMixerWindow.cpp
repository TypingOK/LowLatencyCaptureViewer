#include "ui/AudioMixerWindow.h"
#include "ui/AudioMixerUiPolicy.h"
#include "ui/AudioOnlyHelp.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <commctrl.h>
#include <cstdio>
#include <new>
#include <span>

namespace {
constexpr wchar_t kClassName[] = L"LowLatencyCaptureViewerAudioMixerClass";
constexpr UINT_PTR kTimer = 1;
constexpr UINT kToggle = WM_APP + 7;
enum Id : int {
  kMaster = 1001,
  kLeft,
  kRight,
  kMute,
  kMode,
  kDiagnostics,
  kReset,
  kHelp,
  kSettings,
  kExit,
  kStatus,
  kConnection,
  kClip,
  kMasterLabel,
  kLeftLabel,
  kRightLabel
};
struct State {
  AudioMixerRuntime *runtime = nullptr;
  HWND master = nullptr, left = nullptr, right = nullptr, mute = nullptr,
       mode = nullptr, status = nullptr, connection = nullptr, clip = nullptr;
  bool diagnostics = false, minimized = false;
  uint64_t startedMs = GetTickCount64();
  UINT dpi = 96;
  HFONT font = nullptr;
  std::array<float, SpectrumSampleTap::kCapacity> samples{};
  std::array<float, kSpectrumBarCount> bars{};
};
int Sc(const State &s, int v) { return MulDiv(v, static_cast<int>(s.dpi), 96); }
State *St(HWND h) {
  return reinterpret_cast<State *>(GetWindowLongPtrW(h, GWLP_USERDATA));
}
void Enable(State &s, bool on) {
  s.runtime->spectrumTap.SetEnabled(on);
  s.runtime->meters.enabled.store(on, std::memory_order_release);
  if (!on) {
    s.runtime->meters.leftPeak.store(0);
    s.runtime->meters.rightPeak.store(0);
  }
}
void Apply(State &s) {
  auto v = s.runtime->controls.Load();
  v.masterPercent = static_cast<int>(SendMessageW(s.master, TBM_GETPOS, 0, 0));
  v.leftPercent = static_cast<int>(SendMessageW(s.left, TBM_GETPOS, 0, 0));
  v.rightPercent = static_cast<int>(SendMessageW(s.right, TBM_GETPOS, 0, 0));
  v.muted = SendMessageW(s.mute, BM_GETCHECK, 0, 0) == BST_CHECKED;
  v.channelMode = static_cast<AudioChannelMode>((std::clamp)(
      static_cast<int>(SendMessageW(s.mode, CB_GETCURSEL, 0, 0)), 0, 4));
  s.runtime->settings.volumePercent = v.masterPercent;
  s.runtime->settings.leftVolumePercent = v.leftPercent;
  s.runtime->settings.rightVolumePercent = v.rightPercent;
  s.runtime->settings.audioMuted = v.muted;
  s.runtime->settings.channelMode = v.channelMode;
  s.runtime->controls.Set(v);
}
void Font(State &s, HWND h) {
  if (s.font)
    DeleteObject(s.font);
  NONCLIENTMETRICSW n{sizeof(n)};
  SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(n), &n, 0, s.dpi);
  s.font = CreateFontIndirectW(&n.lfMessageFont);
  EnumChildWindows(
      h,
      [](HWND c, LPARAM f) {
        SendMessageW(c, WM_SETFONT, f, TRUE);
        return TRUE;
      },
      reinterpret_cast<LPARAM>(s.font));
}
void Layout(State &s, HWND h) {
  auto mv = [&](int id, int x, int y, int w, int z) {
    if (HWND c = GetDlgItem(h, id))
      MoveWindow(c, Sc(s, x), Sc(s, y), Sc(s, w), Sc(s, z), TRUE);
  };
  mv(kMasterLabel, 18, 18, 75, 22);
  mv(kLeftLabel, 18, 52, 75, 22);
  mv(kRightLabel, 18, 86, 75, 22);
  mv(kMaster, 95, 14, 250, 30);
  mv(kLeft, 95, 48, 250, 30);
  mv(kRight, 95, 82, 250, 30);
  mv(kMute, 360, 18, 100, 24);
  mv(kMode, 360, 52, 150, 150);
  mv(kDiagnostics, 360, 88, 90, 26);
  mv(kReset, 455, 88, 90, 26);
  mv(kHelp, 360, 122, 70, 26);
  mv(kSettings, 435, 122, 70, 26);
  mv(kExit, 510, 122, 70, 26);
  mv(kConnection, 18, 150, 564, 20);
  mv(kClip, 430, 195, 150, 20);
  auto l = CalculateAudioMixerLayout(s.diagnostics, s.dpi);
  MoveWindow(s.status, l.diagnosticsRect.left, l.diagnosticsRect.top,
             l.diagnosticsRect.right - l.diagnosticsRect.left,
             l.diagnosticsRect.bottom - l.diagnosticsRect.top, TRUE);
  ShowWindow(s.status, s.diagnostics ? SW_SHOW : SW_HIDE);
}
void Resize(State &s, HWND h) {
  auto l = CalculateAudioMixerLayout(s.diagnostics, s.dpi);
  RECT r{0, 0, l.clientSize.cx, l.clientSize.cy};
  AdjustWindowRectExForDpi(
      &r, static_cast<DWORD>(GetWindowLongPtrW(h, GWL_STYLE)), FALSE,
      static_cast<DWORD>(GetWindowLongPtrW(h, GWL_EXSTYLE)), s.dpi);
  SetWindowPos(h, nullptr, 0, 0, r.right - r.left, r.bottom - r.top,
               SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  Layout(s, h);
}
void Refresh(State &s, HWND h) {
  if (s.minimized)
    return;
  size_t n = s.runtime->spectrumTap.TakeLatest(s.samples);
  if (n) {
    auto next = CalculateSpectrumBars(
        std::span<const float>(s.samples.data(), n), kSampleRate);
    for (size_t i = 0; i < s.bars.size(); ++i)
      s.bars[i] += (next[i] - s.bars[i]) * .35f;
  }
  wchar_t line[1024]{};
  swprintf_s(line, L"연결 상태: %s · 입력: %s   →   출력: %s",
             s.runtime->running.load(std::memory_order_relaxed)
                 ? L"실행 중"
                 : L"중지됨",
             s.runtime->captureAudioName.empty()
                 ? L"선택 오디오 입력"
                 : s.runtime->captureAudioName.c_str(),
             s.runtime->outputName.empty() ? L"Windows 기본 장치"
                                           : s.runtime->outputName.c_str());
  SetWindowTextW(s.connection, line);
  auto clipped = s.runtime->clippedFrames.load(std::memory_order_relaxed);
  swprintf_s(line, L"클리핑: %llu", static_cast<unsigned long long>(clipped));
  SetWindowTextW(s.clip, line);
  if (s.diagnostics) {
    auto q = s.runtime->latencyStats.Snapshot();
    const auto controls = s.runtime->controls.Load();
    const uint64_t elapsedSeconds =
        (GetTickCount64() - s.startedMs) / 1000;
    const uint16_t leftPeak =
        s.runtime->meters.leftPeak.load(std::memory_order_relaxed);
    const uint16_t rightPeak =
        s.runtime->meters.rightPeak.load(std::memory_order_relaxed);
    swprintf_s(line,
               L"입력 형식: PCM 48 kHz / 16-bit / stereo · 경과 %llu s\r\n"
               L"gain: master %d%% · L %d%% · R %d%% · peak %u/%u · clipped %llu\r\n"
               L"패킷 %u frames / %.2f ms · ring %u · resampler %u · padding "
               L"%u/%u\r\n앱 내부 추정 지연: current %.2f ms · min %.2f · max "
               L"%.2f · avg %.2f · recent %.2f\r\nunderrun %llu · overrun %llu "
               L"· late %llu · drift %+d ppm",
               static_cast<unsigned long long>(elapsedSeconds),
               controls.masterPercent, controls.leftPercent,
               controls.rightPercent, leftPeak, rightPeak,
               static_cast<unsigned long long>(clipped),
               s.runtime->capturePacketFrames.load(),
               s.runtime->captureIntervalUs.load() / 1000.,
               s.runtime->ringFrames.load(), s.runtime->resamplerFrames.load(),
               s.runtime->wasapiPaddingFrames.load(),
               s.runtime->actualBufferFrames.load(), q.currentUs / 1000.,
               q.minimumUs / 1000., q.maximumUs / 1000., q.averageUs / 1000.,
               q.recentAverageUs / 1000.,
               static_cast<unsigned long long>(s.runtime->underruns.load()),
               static_cast<unsigned long long>(s.runtime->overruns.load()),
               static_cast<unsigned long long>(s.runtime->latePackets.load()),
               s.runtime->resamplePpm.load());
    SetWindowTextW(s.status, line);
  }
  auto l = CalculateAudioMixerLayout(s.diagnostics, s.dpi);
  InvalidateRect(h, &l.meterRect, FALSE);
  InvalidateRect(h, &l.spectrumRect, FALSE);
}
void Paint(State &s, HDC dc) {
  auto l = CalculateAudioMixerLayout(s.diagnostics, s.dpi);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, RGB(235, 235, 235));
  uint16_t p[2] = {s.runtime->meters.leftPeak.load(),
                   s.runtime->meters.rightPeak.load()};
  for (int i = 0; i < 2; ++i) {
    int y = l.meterRect.top + Sc(s, i * 21);
    RECT label{l.meterRect.left, y, l.meterRect.left + Sc(s, 20),
               y + Sc(s, 16)};
    DrawTextW(dc, i ? L"R" : L"L", -1, &label, DT_LEFT);
    RECT track{l.meterRect.left + Sc(s, 22), y, l.meterRect.right,
               y + Sc(s, 14)};
    FrameRect(dc, &track,
              reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
    RECT fill = track;
    fill.right = fill.left + MulDiv(track.right - track.left, p[i], 32768);
    HBRUSH b =
        CreateSolidBrush(p[i] > 32000 ? RGB(230, 60, 45) : RGB(45, 185, 110));
    FillRect(dc, &fill, b);
    DeleteObject(b);
  }
  int w = (l.spectrumRect.right - l.spectrumRect.left) /
          static_cast<int>(kSpectrumBarCount);
  HBRUSH b = CreateSolidBrush(RGB(45, 185, 110));
  for (size_t i = 0; i < s.bars.size(); ++i) {
    int z = static_cast<int>(
        std::lround(s.bars[i] * (l.spectrumRect.bottom - l.spectrumRect.top)));
    RECT bar{l.spectrumRect.left + static_cast<int>(i) * w + 1,
             l.spectrumRect.bottom - z,
             l.spectrumRect.left + static_cast<int>(i + 1) * w - 1,
             l.spectrumRect.bottom};
    FillRect(dc, &bar, b);
  }
  DeleteObject(b);
  FrameRect(dc, &l.spectrumRect,
            reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
}
LRESULT CALLBACK Child(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR,
                       DWORD_PTR) {
  if (IsAudioMixerDiagnosticsKey(m, w)) {
    SendMessageW(GetParent(h), kToggle, 0, 0);
    return 0;
  }
  return DefSubclassProc(h, m, w, l);
}
LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  State *s = St(h);
  if (m == WM_NCCREATE) {
    auto *c = reinterpret_cast<CREATESTRUCTW *>(l);
    s = new (std::nothrow) State{};
    if (!s)
      return FALSE;
    s->runtime = static_cast<AudioMixerRuntime *>(c->lpCreateParams);
    SetLastError(0);
    if (!SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s)) &&
        GetLastError()) {
      delete s;
      return FALSE;
    }
  }
  switch (m) {
  case WM_CREATE: {
    s->dpi = GetDpiForWindow(h);
    HINSTANCE inst = reinterpret_cast<LPCREATESTRUCTW>(l)->hInstance;
    auto make = [&](LPCWSTR cls, LPCWSTR txt, DWORD style, int id) {
      HWND c = CreateWindowExW(
          0, cls, txt, WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1, h,
          reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst, nullptr);
      if (c)
        SetWindowSubclass(c, Child, 1, 0);
      return c;
    };
    make(L"STATIC", L"전체", 0, kMasterLabel);
    make(L"STATIC", L"왼쪽", 0, kLeftLabel);
    make(L"STATIC", L"오른쪽", 0, kRightLabel);
    auto slider = [&](int id, int value) {
      HWND c = make(TRACKBAR_CLASSW, nullptr, TBS_AUTOTICKS | WS_TABSTOP, id);
      SendMessageW(c, TBM_SETRANGE, TRUE, MAKELPARAM(0, 200));
      SendMessageW(c, TBM_SETPOS, TRUE, value);
      return c;
    };
    s->master = slider(kMaster, s->runtime->settings.volumePercent);
    s->left = slider(kLeft, s->runtime->settings.leftVolumePercent);
    s->right = slider(kRight, s->runtime->settings.rightVolumePercent);
    s->mute = make(L"BUTTON", L"음소거", BS_AUTOCHECKBOX | WS_TABSTOP, kMute);
    SendMessageW(s->mute, BM_SETCHECK,
                 s->runtime->settings.audioMuted ? BST_CHECKED : BST_UNCHECKED,
                 0);
    s->mode = make(L"COMBOBOX", nullptr, CBS_DROPDOWNLIST | WS_TABSTOP, kMode);
    for (auto *item :
         {L"Stereo", L"Mono", L"Left to Both", L"Right to Both", L"Swap"})
      SendMessageW(s->mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item));
    SendMessageW(s->mode, CB_SETCURSEL,
                 static_cast<int>(s->runtime->settings.channelMode), 0);
    make(L"BUTTON", L"Tab: 진단", WS_TABSTOP, kDiagnostics);
    make(L"BUTTON", L"통계 초기화", WS_TABSTOP, kReset);
    make(L"BUTTON", L"도움말", WS_TABSTOP, kHelp);
    make(L"BUTTON", L"설정", WS_TABSTOP, kSettings);
    make(L"BUTTON", L"종료", WS_TABSTOP, kExit);
    s->connection = make(L"STATIC", L"연결 준비 중", SS_LEFT, kConnection);
    s->clip = make(L"STATIC", L"클리핑: 0", SS_RIGHT, kClip);
    s->status = make(L"STATIC", L"", SS_LEFT, kStatus);
    Font(*s, h);
    Layout(*s, h);
    Enable(*s, true);
    SetTimer(h, kTimer, 50, nullptr);
    return 0;
  }
  case WM_TIMER:
    if (s && w == kTimer)
      Refresh(*s, h);
    return 0;
  case WM_HSCROLL:
    if (s)
      Apply(*s);
    return 0;
  case kToggle:
    SendMessageW(h, WM_COMMAND, kDiagnostics, 0);
    return 0;
  case WM_COMMAND:
    if (!s)
      break;
    switch (LOWORD(w)) {
    case kMute:
    case kMode:
      Apply(*s);
      return 0;
    case kDiagnostics:
      s->diagnostics = !s->diagnostics;
      Resize(*s, h);
      return 0;
    case kReset:
      s->runtime->latencyStats.RequestReset(GetTickCount64(), 2000);
      return 0;
    case kHelp:
      ShowAudioOnlyHelp(GetModuleHandleW(nullptr), h, 1,
                        s->runtime->settings.audioOnlyHelpVersionSeen);
      return 0;
    case kSettings:
      s->runtime->restartToSettings.store(true, std::memory_order_release);
      DestroyWindow(h);
      return 0;
    case kExit:
      DestroyWindow(h);
      return 0;
    }
    break;
  case WM_SIZE:
    if (s) {
      bool min = w == SIZE_MINIMIZED;
      if (s->minimized != min) {
        s->minimized = min;
        Enable(*s, SpectrumEnabledForWindowState(min));
      }
    }
    return 0;
  case WM_DPICHANGED:
    if (s) {
      s->dpi = HIWORD(w);
      const RECT *r = reinterpret_cast<const RECT *>(l);
      SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left,
                   r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      Font(*s, h);
      Resize(*s, h);
    }
    return 0;
  case WM_KEYDOWN:
    if (s && IsAudioMixerDiagnosticsKey(m, w)) {
      SendMessageW(h, kToggle, 0, 0);
      return 0;
    }
    break;
  case WM_CTLCOLORSTATIC: {
    HDC dc = reinterpret_cast<HDC>(w);
    const bool clipping = s && reinterpret_cast<HWND>(l) == s->clip &&
                          s->runtime->clippedFrames.load(
                              std::memory_order_relaxed) > 0;
    SetTextColor(dc, clipping ? RGB(255, 90, 70) : RGB(235, 235, 235));
    SetBkMode(dc, TRANSPARENT);
    return reinterpret_cast<LRESULT>(GetStockObject(BLACK_BRUSH));
  }
  case WM_PAINT:
    if (s) {
      PAINTSTRUCT p{};
      HDC dc = BeginPaint(h, &p);
      Paint(*s, dc);
      EndPaint(h, &p);
      return 0;
    }
    break;
  case WM_CLOSE:
    DestroyWindow(h);
    return 0;
  case WM_DESTROY:
    if (s) {
      KillTimer(h, kTimer);
      Enable(*s, false);
      s->runtime->running.store(false, std::memory_order_release);
      PostQuitMessage(0);
    }
    return 0;
  case WM_NCDESTROY:
    if (s) {
      if (s->font)
        DeleteObject(s->font);
      delete s;
      SetWindowLongPtrW(h, GWLP_USERDATA, 0);
    }
    return 0;
  }
  return DefWindowProcW(h, m, w, l);
}
} // namespace
HWND CreateAudioMixerWindow(HINSTANCE i, AudioMixerRuntime &r) {
  WNDCLASSW wc{};
  wc.lpfnWndProc = Proc;
  wc.hInstance = i;
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
  wc.lpszClassName = kClassName;
  if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    return nullptr;
  UINT dpi = GetDpiForSystem();
  auto l = CalculateAudioMixerLayout(false, dpi);
  RECT q{0, 0, l.clientSize.cx, l.clientSize.cy};
  DWORD style =
      WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE;
  AdjustWindowRectExForDpi(&q, style, FALSE, 0, dpi);
  HWND w = CreateWindowExW(0, kClassName,
                           L"Low Latency Capture Viewer - Audio Mixer", style,
                           CW_USEDEFAULT, CW_USEDEFAULT, q.right - q.left,
                           q.bottom - q.top, nullptr, nullptr, i, &r);
  if (w) {
    ShowWindow(w, SW_SHOW);
    UpdateWindow(w);
  }
  return w;
}
void DestroyAudioMixerWindow(HWND w) noexcept {
  if (w && IsWindow(w))
    DestroyWindow(w);
}
