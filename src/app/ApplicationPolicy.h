#pragma once
#include "app/AppTypes.h"
#include "config/AppSettings.h"
#include <cstdint>
enum class StartupSurface { Viewer, AudioMixer };
StartupSurface StartupSurfaceFor(RunMode mode) noexcept;
bool RequiresVideoHost(RunMode mode) noexcept;
bool ShouldWriteAudioSummary(uint64_t nowMs, uint64_t lastMs) noexcept;
struct AudioOnlyWorkerShutdown {
  void *context = nullptr;
  void (*signalCapture)(void *) = nullptr;
  void (*joinCapture)(void *) = nullptr;
  void (*stopWasapi)(void *) = nullptr;
};
void StopAudioOnlyWorkers(const AudioOnlyWorkerShutdown &shutdown) noexcept;
void RestoreVideoSettingsForAudioOnly(AppSettings &target,
                                      const AppSettings &saved);
