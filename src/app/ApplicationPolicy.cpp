#include "app/ApplicationPolicy.h"
StartupSurface StartupSurfaceFor(RunMode mode) noexcept {
  return mode == RunMode::AudioOnly ? StartupSurface::AudioMixer
                                    : StartupSurface::Viewer;
}
bool RequiresVideoHost(RunMode mode) noexcept {
  return mode == RunMode::VideoAndAudio;
}
bool CanStartCapture(RunMode mode, bool videoAvailable,
                     bool /* audioAvailable */) noexcept {
  return mode == RunMode::AudioOnly || videoAvailable;
}
bool ShouldWriteAudioSummary(uint64_t nowMs, uint64_t lastMs) noexcept {
  return lastMs == UINT64_MAX || nowMs - lastMs >= 10000;
}
void StopAudioOnlyWorkers(const AudioOnlyWorkerShutdown &s) noexcept {
  if (s.signalCapture)
    s.signalCapture(s.context);
  if (s.joinCapture)
    s.joinCapture(s.context);
  if (s.stopWasapi)
    s.stopWasapi(s.context);
}

void RestoreVideoSettingsForAudioOnly(AppSettings &target,
                                      const AppSettings &saved) {
  target.videoPreset = saved.videoPreset;
  target.pixelFormat = saved.pixelFormat;
  target.videoFrameRate = saved.videoFrameRate;
  target.presentationMode = saved.presentationMode;
  target.scalingMode = saved.scalingMode;
  target.pixelPerfect = saved.pixelPerfect;
  target.relativeWindowSize = saved.relativeWindowSize;
  target.relativeWindowScalePpm = saved.relativeWindowScalePpm;
  target.borderlessWindow = saved.borderlessWindow;
  target.windowSnap = saved.windowSnap;
  target.hasWindowPosition = saved.hasWindowPosition;
  target.windowX = saved.windowX;
  target.windowY = saved.windowY;
  target.monitorDevice = saved.monitorDevice;
}
std::wstring_view AudioMixerSmokeAbsenceMarkers() noexcept{return L"capture-graph=not-created\nvideo-pin=not-created\nmedia-foundation-decoder=not-created\nd3d11=not-created\nswapchain=not-created\nvideo-processor-blt=not-called\npresent=not-called\n";}
SettingsModeRowLayout CalculateSettingsModeRowLayout(UINT dpi) noexcept{auto s=[dpi](int v){return MulDiv(v,dpi?dpi:96,96);};return{{s(105),s(536),s(290),s(560)},{s(300),s(536),s(324),s(560)},{s(745),s(590),s(825),s(620)},{s(835),s(590),s(915),s(620)}};}
bool SettingsModeHelpVisible(RunMode) noexcept{return true;}
CaptureAudioRowLayout CalculateCaptureAudioRowLayout(UINT dpi) noexcept {
  const auto s = [dpi](int value) { return MulDiv(value, dpi ? dpi : 96, 96); };
  return {{s(630), s(108), s(895), s(328)}, {s(901), s(108), s(925), s(132)}};
}
CaptureAudioWarningLayout CalculateCaptureAudioWarningLayout(UINT dpi) noexcept {
  const auto s = [dpi](int value) { return MulDiv(value, dpi ? dpi : 96, 96); };
  return {{s(505), s(140), s(925), s(188)},
          {s(505), s(278), s(925), s(306)}};
}
SettingsWindowBehaviorLayout CalculateSettingsWindowBehaviorLayout(UINT dpi) noexcept {
  const auto s = [dpi](int value) { return MulDiv(value, dpi ? dpi : 96, 96); };
  return {{s(525), s(406), s(925), s(442)},
          {s(505), s(448), s(925), s(476)},
          {s(505), s(482), s(925), s(510)},
          {s(505), s(524), s(925), s(552)},
          {s(505), s(558), s(925), s(586)}};
}
