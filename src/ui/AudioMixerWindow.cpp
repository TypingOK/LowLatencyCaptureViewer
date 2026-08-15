#include "ui/AudioMixerWindow.h"
#include "ui/AudioMixerUiPolicy.h"
#include "ui/AudioOnlyHelp.h"
#include "audio/WasapiRenderer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <commctrl.h>
#include <cstdio>
#include <new>
#include <span>
#include <string>
#include <uxtheme.h>
#include <dwmapi.h>

namespace {
constexpr wchar_t kClassName[] = L"LowLatencyCaptureViewerAudioMixerClass";
constexpr UINT_PTR kTimer = 1;
constexpr UINT kToggle = WM_APP + 7;
constexpr UINT kCommitGain = WM_APP + 8;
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
  ,kMasterEdit,kLeftEdit,kRightEdit,kMasterPercent,kLeftPercent,kRightPercent,
  kInput,kOutput,kTheme
};
struct State {
  AudioMixerRuntime *runtime = nullptr;
  HWND master = nullptr, left = nullptr, right = nullptr, mute = nullptr,
       mode = nullptr, status = nullptr, connection = nullptr, clip = nullptr,
       input = nullptr, output = nullptr, theme = nullptr;
  HWND edits[3]{};
  bool diagnostics = false, minimized = false;
  uint64_t startedMs = GetTickCount64();
  UINT dpi = 96;
  HFONT font = nullptr;
  HBRUSH background = nullptr, field = nullptr;
  std::array<float, SpectrumSampleTap::kCapacity> samples{};
  std::array<float, kSpectrumBarCount> bars{};
  uint64_t endpointGeneration=0;
};
bool Dark(const State& s){return s.runtime->settings.audioMixerTheme==AudioMixerTheme::Dark;}
void Brushes(State& s){
  if(s.background)DeleteObject(s.background); if(s.field)DeleteObject(s.field);
  s.background=CreateSolidBrush(Dark(s)?RGB(24,24,24):GetSysColor(COLOR_WINDOW));
  s.field=CreateSolidBrush(Dark(s)?RGB(40,40,40):GetSysColor(COLOR_WINDOW));
}
void ApplyTheme(State& s,HWND h){
  Brushes(s);const BOOL dark=Dark(s);DwmSetWindowAttribute(h,20,&dark,sizeof(dark));
  EnumChildWindows(h,[](HWND c,LPARAM p){SetWindowTheme(c,p?L"DarkMode_Explorer":L"Explorer",nullptr);return TRUE;},dark?1:0);
  RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_FRAME);
}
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
void SetGainText(State& s,int index,int value){
  wchar_t text[8]{}; swprintf_s(text,L"%d",value); SetWindowTextW(s.edits[index],text);
}
int GainValue(const State& s,int index){const auto v=s.runtime->controls.Load();return index==0?v.masterPercent:index==1?v.leftPercent:v.rightPercent;}
void CommitGain(State& s,int index){
  wchar_t text[32]{}; GetWindowTextW(s.edits[index],text,32);
  auto parsed=ParseAudioGainPercent(text); if(!parsed){SetGainText(s,index,GainValue(s,index));return;}
  SendMessageW(index==0?s.master:index==1?s.left:s.right,TBM_SETPOS,TRUE,*parsed);
  SetGainText(s,index,*parsed); Apply(s);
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
  RECT client{};GetClientRect(h,&client);
  SIZE size{client.right,client.bottom}; auto l=CalculateAudioMixerLayout(s.diagnostics,s.dpi,size);
  auto moveRect=[&](HWND w,const RECT&r){MoveWindow(w,r.left,r.top,r.right-r.left,r.bottom-r.top,TRUE);};
  for(int i=0;i<3;++i){moveRect(GetDlgItem(h,kMasterLabel+i),l.gainLabelRects[i]);moveRect(i==0?s.master:i==1?s.left:s.right,l.gainSliderRects[i]);moveRect(s.edits[i],l.gainEditRects[i]);moveRect(GetDlgItem(h,kMasterPercent+i),l.gainPercentRects[i]);}
  moveRect(s.mute,l.muteRect);moveRect(s.mode,l.modeRect);
  for(int i=0;i<6;++i)moveRect(GetDlgItem(h,kDiagnostics+i),l.commandRects[i]);
  moveRect(s.connection,l.connectionRect);moveRect(s.input,l.inputRect);moveRect(s.output,l.outputRect);moveRect(s.clip,l.clipRect);
  MoveWindow(s.status, l.diagnosticsRect.left, l.diagnosticsRect.top,
             l.diagnosticsRect.right - l.diagnosticsRect.left,
             l.diagnosticsRect.bottom - l.diagnosticsRect.top, TRUE);
  ShowWindow(s.status, s.diagnostics ? SW_SHOW : SW_HIDE);
}
void EnsureMinimum(State &s, HWND h) {
  auto policy=CalculateAudioMixerSizePolicy(s.diagnostics,s.dpi);
  RECT client{};GetClientRect(h,&client);
  if(client.right>=policy.minimumClient.cx&&client.bottom>=policy.minimumClient.cy){Layout(s,h);return;}
  RECT r{0,0,(std::max)(client.right,policy.minimumClient.cx),(std::max)(client.bottom,policy.minimumClient.cy)};
  AdjustWindowRectExForDpi(
      &r, static_cast<DWORD>(GetWindowLongPtrW(h, GWL_STYLE)), FALSE,
      static_cast<DWORD>(GetWindowLongPtrW(h, GWL_EXSTYLE)), s.dpi);
  SetWindowPos(h,nullptr,0,0,r.right-r.left,r.bottom-r.top,
               SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  Layout(s,h);
}
void Refresh(State &s, HWND h) {
  if (s.minimized)
    return;
  if(s.runtime->renderer){const auto generation=s.runtime->renderer->ActiveEndpointGeneration();if(ShouldRefreshEndpointName(s.endpointGeneration,generation)){s.runtime->outputName=s.runtime->renderer->ActiveEndpointName();s.endpointGeneration=generation;}}
  size_t n = s.runtime->spectrumTap.TakeLatest(s.samples);
  if (n) {
    auto next = CalculateSpectrumBars(
        std::span<const float>(s.samples.data(), n), kSampleRate);
    for(size_t i=0;i<s.bars.size();++i){const float rate=next[i]>s.bars[i]?.55f:.16f;s.bars[i]+=(next[i]-s.bars[i])*rate;}
  }
  wchar_t line[1024]{};
  swprintf_s(line, L"연결 상태: %s",
             s.runtime->running.load(std::memory_order_relaxed)
                 ? L"실행 중"
                 : L"중지됨");
  SetWindowTextW(s.connection, line);
  swprintf_s(line,L"입력: %s",s.runtime->captureAudioName.empty()?L"선택 오디오 입력":s.runtime->captureAudioName.c_str());SetWindowTextW(s.input,line);
  swprintf_s(line,L"출력: %s",s.runtime->outputName.empty()?L"Windows 기본 장치":s.runtime->outputName.c_str());SetWindowTextW(s.output,line);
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
  RECT client{};GetClientRect(h,&client);auto l=CalculateAudioMixerLayout(s.diagnostics,s.dpi,{client.right,client.bottom});
  InvalidateRect(h, &l.meterRect, FALSE);
  InvalidateRect(h, &l.spectrumRect, FALSE);
}
void Paint(State &s, HWND h, HDC dc) {
  RECT client{};GetClientRect(h,&client);auto l=CalculateAudioMixerLayout(s.diagnostics,s.dpi,{client.right,client.bottom});
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, Dark(s)?RGB(235,235,235):RGB(25,25,25));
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
              reinterpret_cast<HBRUSH>(GetStockObject(Dark(s)?WHITE_BRUSH:BLACK_BRUSH)));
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
    if(s.bars[i]>0.0f)z=(std::max)(1,z);
    RECT bar{l.spectrumRect.left + static_cast<int>(i) * w + 1,
             l.spectrumRect.bottom - z,
             l.spectrumRect.left + static_cast<int>(i + 1) * w - 1,
             l.spectrumRect.bottom};
    FillRect(dc, &bar, b);
  }
  DeleteObject(b);
  FrameRect(dc, &l.spectrumRect,
            reinterpret_cast<HBRUSH>(GetStockObject(Dark(s)?WHITE_BRUSH:BLACK_BRUSH)));
}
LRESULT CALLBACK Child(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR,
                       DWORD_PTR) {
  if (IsAudioMixerDiagnosticsKey(m, w)) {
    SendMessageW(GetParent(h), kToggle, 0, 0);
    return 0;
  }
  const int id=GetDlgCtrlID(h);
  if(id>=kMasterEdit&&id<=kRightEdit){
    if(m==WM_KEYDOWN&&(w==VK_UP||w==VK_DOWN||w==VK_PRIOR||w==VK_NEXT)){
      wchar_t t[32]{};GetWindowTextW(h,t,32);auto parsed=ParseAudioGainPercent(t);
      auto* state=St(GetParent(h));const int value=AdjustAudioGainPercent(parsed.value_or(state?GainValue(*state,id-kMasterEdit):0),static_cast<UINT>(w));
      swprintf_s(t,L"%d",value);SetWindowTextW(h,t);SendMessageW(GetParent(h),kCommitGain,id,0);return 0;
    }
    if(m==WM_KEYDOWN&&w==VK_RETURN){SendMessageW(GetParent(h),kCommitGain,id,0);return 0;}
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
    if(s->runtime&&s->runtime->renderer)s->endpointGeneration=s->runtime->renderer->ActiveEndpointGeneration();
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
    make(L"STATIC",L"%",0,kMasterPercent); make(L"STATIC",L"%",0,kLeftPercent); make(L"STATIC",L"%",0,kRightPercent);
    auto slider = [&](int id, int value) {
      HWND c = make(TRACKBAR_CLASSW, nullptr, TBS_AUTOTICKS | WS_TABSTOP, id);
      SendMessageW(c, TBM_SETRANGE, TRUE, MAKELPARAM(0, 200));
      SendMessageW(c, TBM_SETPOS, TRUE, value);
      return c;
    };
    s->master = slider(kMaster, s->runtime->settings.volumePercent);
    s->left = slider(kLeft, s->runtime->settings.leftVolumePercent);
    s->right = slider(kRight, s->runtime->settings.rightVolumePercent);
    auto edit=[&](int id,int value){HWND c=make(L"EDIT",L"",ES_NUMBER|ES_CENTER|WS_BORDER|WS_TABSTOP,id);wchar_t t[8]{};swprintf_s(t,L"%d",value);SetWindowTextW(c,t);return c;};
    s->edits[0]=edit(kMasterEdit,s->runtime->settings.volumePercent);
    s->edits[1]=edit(kLeftEdit,s->runtime->settings.leftVolumePercent);
    s->edits[2]=edit(kRightEdit,s->runtime->settings.rightVolumePercent);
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
    s->theme=make(L"BUTTON",AudioMixerThemeActionLabel(s->runtime->settings.audioMixerTheme).data(),WS_TABSTOP,kTheme);
    make(L"BUTTON", L"종료", WS_TABSTOP, kExit);
    s->connection = make(L"STATIC", L"연결 준비 중", SS_LEFT, kConnection);
    s->input=make(L"STATIC",L"입력:",SS_LEFT|SS_ENDELLIPSIS,kInput);
    s->output=make(L"STATIC",L"출력:",SS_LEFT|SS_ENDELLIPSIS,kOutput);
    s->clip = make(L"STATIC", L"클리핑: 0", SS_RIGHT, kClip);
    s->status = make(L"STATIC", L"", SS_LEFT, kStatus);
    Font(*s, h);
    ApplyTheme(*s,h);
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
    if(s){Apply(*s);const auto values=s->runtime->controls.Load();SetGainText(*s,0,values.masterPercent);SetGainText(*s,1,values.leftPercent);SetGainText(*s,2,values.rightPercent);}
    return 0;
  case kToggle:
    SendMessageW(h, WM_COMMAND, kDiagnostics, 0);
    return 0;
  case kCommitGain:
    if(s)CommitGain(*s,static_cast<int>(w)-kMasterEdit);
    return 0;
  case WM_COMMAND:
    if (!s)
      break;
    if(HIWORD(w)==EN_KILLFOCUS&&LOWORD(w)>=kMasterEdit&&LOWORD(w)<=kRightEdit){CommitGain(*s,LOWORD(w)-kMasterEdit);return 0;}
    switch (LOWORD(w)) {
    case kMute:
    case kMode:
      Apply(*s);
      return 0;
    case kDiagnostics:
      s->diagnostics = !s->diagnostics;
      EnsureMinimum(*s,h);
      return 0;
    case kReset:
      s->runtime->latencyStats.RequestReset(GetTickCount64(), 2000);
      return 0;
    case kHelp:
      ShowAudioOnlyHelp(GetModuleHandleW(nullptr), h, 1,
                        s->runtime->settings.audioOnlyHelpVersionSeen,AudioOnlyHelpInvocation::Manual);
      return 0;
    case kTheme:
      s->runtime->settings.audioMixerTheme=Dark(*s)?AudioMixerTheme::Light:AudioMixerTheme::Dark;
      SetWindowTextW(s->theme,AudioMixerThemeActionLabel(s->runtime->settings.audioMixerTheme).data());ApplyTheme(*s,h);return 0;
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
      if(!min)Layout(*s,h);
    }
    return 0;
  case WM_GETMINMAXINFO:
    if(s){auto p=CalculateAudioMixerSizePolicy(s->diagnostics,s->dpi);RECT r{0,0,p.minimumClient.cx,p.minimumClient.cy};AdjustWindowRectExForDpi(&r,static_cast<DWORD>(GetWindowLongPtrW(h,GWL_STYLE)),FALSE,static_cast<DWORD>(GetWindowLongPtrW(h,GWL_EXSTYLE)),s->dpi);auto* info=reinterpret_cast<MINMAXINFO*>(l);info->ptMinTrackSize={r.right-r.left,r.bottom-r.top};return 0;}
    break;
  case WM_DPICHANGED:
    if (s) {
      s->dpi = HIWORD(w);
      const RECT *r = reinterpret_cast<const RECT *>(l);
      SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left,
                   r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      Font(*s, h);
      Layout(*s,h);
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
    SetTextColor(dc,clipping?RGB(220,55,45):(Dark(*s)?RGB(235,235,235):RGB(25,25,25)));
    SetBkMode(dc, TRANSPARENT);
    return reinterpret_cast<LRESULT>(s?s->background:GetStockObject(WHITE_BRUSH));
  }
  case WM_CTLCOLOREDIT:{HDC dc=reinterpret_cast<HDC>(w);SetTextColor(dc,Dark(*s)?RGB(245,245,245):RGB(20,20,20));SetBkColor(dc,Dark(*s)?RGB(40,40,40):GetSysColor(COLOR_WINDOW));return reinterpret_cast<LRESULT>(s->field);}
  case WM_ERASEBKGND:
    if(s){RECT r{};GetClientRect(h,&r);FillRect(reinterpret_cast<HDC>(w),&r,s->background);return 1;}
    break;
  case WM_PAINT:
    if (s) {
      PAINTSTRUCT p{};
      HDC dc = BeginPaint(h, &p);
      Paint(*s,h,dc);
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
      if(s->background)DeleteObject(s->background); if(s->field)DeleteObject(s->field);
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
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW+1);
  wc.lpszClassName = kClassName;
  if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    return nullptr;
  UINT dpi = GetDpiForSystem();
  auto size=CalculateAudioMixerSizePolicy(false,dpi).defaultClient;
  RECT q{0,0,size.cx,size.cy};
  DWORD style =
      WS_OVERLAPPEDWINDOW | WS_VISIBLE;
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
