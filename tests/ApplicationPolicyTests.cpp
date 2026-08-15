#include "app/ApplicationPolicy.h"
#include <cstdlib>
void Require(bool value) {
  if (!value)
    std::abort();
}
int wmain() {
  Require(StartupSurfaceFor(RunMode::VideoAndAudio) == StartupSurface::Viewer);
  Require(StartupSurfaceFor(RunMode::AudioOnly) == StartupSurface::AudioMixer);
  Require(RequiresVideoHost(RunMode::VideoAndAudio));
  Require(!RequiresVideoHost(RunMode::AudioOnly));
  Require(ShouldWriteAudioSummary(0, UINT64_MAX));
  Require(!ShouldWriteAudioSummary(9999, 0));
  Require(ShouldWriteAudioSummary(10000, 0));
  Require(AudioOnlyShutdownStepAfter(AudioOnlyShutdownStep::SignalCapture) ==
          AudioOnlyShutdownStep::JoinCapture);
  Require(AudioOnlyShutdownStepAfter(AudioOnlyShutdownStep::JoinCapture) ==
          AudioOnlyShutdownStep::StopWasapi);
  return 0;
}
