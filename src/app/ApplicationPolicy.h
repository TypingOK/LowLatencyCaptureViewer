#pragma once
#include "app/AppTypes.h"
#include <cstdint>
enum class StartupSurface { Viewer, AudioMixer };
StartupSurface StartupSurfaceFor(RunMode mode) noexcept;
bool RequiresVideoHost(RunMode mode) noexcept;
bool ShouldWriteAudioSummary(uint64_t nowMs, uint64_t lastMs) noexcept;
enum class AudioOnlyShutdownStep {
  SignalCapture,
  JoinCapture,
  StopWasapi,
  DestroyMixer,
  CloseLog,
  Complete
};
AudioOnlyShutdownStep
AudioOnlyShutdownStepAfter(AudioOnlyShutdownStep step) noexcept;
