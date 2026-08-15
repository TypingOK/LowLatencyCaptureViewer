#include "app/ApplicationPolicy.h"
#include <cstdlib>
#include <string_view>
void Require(bool value) {
  if (!value)
    std::abort();
}
int wmain() {
  Require(std::wstring_view(kAppVersionLabel) == L"v1.1.0-alpha");
  Require(StartupSurfaceFor(RunMode::VideoAndAudio) == StartupSurface::Viewer);
  Require(StartupSurfaceFor(RunMode::AudioOnly) == StartupSurface::AudioMixer);
  Require(RequiresVideoHost(RunMode::VideoAndAudio));
  Require(!RequiresVideoHost(RunMode::AudioOnly));
  Require(CanStartCapture(RunMode::AudioOnly, false, false));
  Require(CanStartCapture(RunMode::VideoAndAudio, true, false));
  Require(!CanStartCapture(RunMode::VideoAndAudio, false, true));
  Require(!CanStartCapture(RunMode::VideoAndAudio, false, false));
  Require(ShouldWriteAudioSummary(0, UINT64_MAX));
  Require(!ShouldWriteAudioSummary(9999, 0));
  Require(ShouldWriteAudioSummary(10000, 0));
  struct ShutdownTrace {
    int steps[3]{};
    int count = 0;
  } trace;
  StopAudioOnlyWorkers({&trace,
                        [](void *p) {
                          auto &t = *static_cast<ShutdownTrace *>(p);
                          t.steps[t.count++] = 1;
                        },
                        [](void *p) {
                          auto &t = *static_cast<ShutdownTrace *>(p);
                          t.steps[t.count++] = 2;
                        },
                        [](void *p) {
                          auto &t = *static_cast<ShutdownTrace *>(p);
                          t.steps[t.count++] = 3;
                        }});
  Require(trace.count == 3 && trace.steps[0] == 1 && trace.steps[1] == 2 &&
          trace.steps[2] == 3);
  AppSettings saved{};
  saved.videoPreset = VideoPreset::R3840x2160;
  saved.pixelFormat = VideoPixelFormat::Mjpeg;
  saved.videoFrameRate = 30;
  saved.presentationMode = PresentationMode::VSync;
  saved.scalingMode = ScalingMode::Sharp;
  saved.pixelPerfect = false;
  saved.relativeWindowSize = true;
  saved.relativeWindowScalePpm = 777777;
  saved.borderlessWindow = true;
  saved.windowSnap = false;
  saved.hasWindowPosition = true;
  saved.windowX = -20;
  saved.windowY = 30;
  saved.monitorDevice = L"display";
  AppSettings edited = saved;
  edited.videoPreset = VideoPreset::R1920x1080;
  edited.pixelFormat = VideoPixelFormat::Nv12;
  edited.videoFrameRate = 60;
  edited.presentationMode = PresentationMode::AllowTearing;
  edited.scalingMode = ScalingMode::Smooth;
  edited.pixelPerfect = true;
  edited.relativeWindowSize = false;
  edited.relativeWindowScalePpm = 1;
  edited.borderlessWindow = false;
  edited.windowSnap = true;
  edited.hasWindowPosition = false;
  edited.windowX = 0;
  edited.windowY = 0;
  edited.monitorDevice.clear();
  RestoreVideoSettingsForAudioOnly(edited, saved);
  Require(edited.videoPreset == saved.videoPreset &&
          edited.pixelFormat == saved.pixelFormat &&
          edited.videoFrameRate == saved.videoFrameRate);
  Require(edited.presentationMode == saved.presentationMode &&
          edited.scalingMode == saved.scalingMode &&
          edited.pixelPerfect == saved.pixelPerfect);
  Require(edited.relativeWindowSize == saved.relativeWindowSize &&
          edited.relativeWindowScalePpm == saved.relativeWindowScalePpm &&
          edited.borderlessWindow == saved.borderlessWindow &&
          edited.windowSnap == saved.windowSnap);
  Require(edited.hasWindowPosition == saved.hasWindowPosition &&
          edited.windowX == saved.windowX && edited.windowY == saved.windowY &&
          edited.monitorDevice == saved.monitorDevice);
  for(UINT dpi:{96u,144u}){const auto row=CalculateSettingsModeRowLayout(dpi);Require(row.combo.right<=row.help.left);Require(row.help.right<=row.start.left);Require(row.start.right<=row.cancel.left);Require(row.cancel.right<=MulDiv(950,dpi,96));Require(row.help.bottom<=row.start.top);}
  Require(SettingsModeHelpVisible(RunMode::VideoAndAudio));
  Require(SettingsModeHelpVisible(RunMode::AudioOnly));
  for (UINT dpi : {96u, 144u}) {
    const auto row = CalculateCaptureAudioRowLayout(dpi);
    Require(row.combo.right <= row.help.left);
    Require(row.help.right <= MulDiv(950, dpi, 96));
    Require(row.combo.top == row.help.top);
    const auto warning = CalculateCaptureAudioWarningLayout(dpi);
    Require(warning.audioOnly.top >= MulDiv(136, dpi, 96));
    Require(warning.audioOnly.bottom <= MulDiv(196, dpi, 96));
    Require(warning.audioOnly.left >= MulDiv(505, dpi, 96));
    Require(warning.audioOnly.right <= MulDiv(925, dpi, 96));
    Require(warning.videoAndAudio.top >= MulDiv(278, dpi, 96));
    Require(warning.videoAndAudio.bottom <= MulDiv(310, dpi, 96));
  }
  for (UINT dpi : {96u, 144u}) {
    const auto layout = CalculateSettingsWindowBehaviorLayout(dpi);
    Require(layout.relativeWarning.bottom <= layout.borderless.top);
    Require(layout.borderless.bottom <= layout.snap.top);
    Require(layout.snap.bottom <= layout.saveLog.top);
    Require(layout.saveLog.bottom <= layout.showConsole.top);
    Require(layout.showConsole.bottom <= MulDiv(590, dpi, 96));
  }
  return 0;
}
