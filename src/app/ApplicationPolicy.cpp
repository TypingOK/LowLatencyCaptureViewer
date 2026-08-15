#include "app/ApplicationPolicy.h"
StartupSurface StartupSurfaceFor(RunMode mode) noexcept {
  return mode == RunMode::AudioOnly ? StartupSurface::AudioMixer
                                    : StartupSurface::Viewer;
}
bool RequiresVideoHost(RunMode mode) noexcept {
  return mode == RunMode::VideoAndAudio;
}
bool ShouldWriteAudioSummary(uint64_t nowMs, uint64_t lastMs) noexcept {
  return lastMs == UINT64_MAX || nowMs - lastMs >= 10000;
}
AudioOnlyShutdownStep
AudioOnlyShutdownStepAfter(AudioOnlyShutdownStep s) noexcept {
  switch (s) {
  case AudioOnlyShutdownStep::SignalCapture:
    return AudioOnlyShutdownStep::JoinCapture;
  case AudioOnlyShutdownStep::JoinCapture:
    return AudioOnlyShutdownStep::StopWasapi;
  case AudioOnlyShutdownStep::StopWasapi:
    return AudioOnlyShutdownStep::DestroyMixer;
  case AudioOnlyShutdownStep::DestroyMixer:
    return AudioOnlyShutdownStep::CloseLog;
  case AudioOnlyShutdownStep::CloseLog:
    return AudioOnlyShutdownStep::Complete;
  default:
    return AudioOnlyShutdownStep::Complete;
  }
}
