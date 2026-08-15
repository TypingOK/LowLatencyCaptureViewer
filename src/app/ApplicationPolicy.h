#pragma once
#include "app/AppTypes.h"
#include "config/AppSettings.h"
#include <cstdint>
#include <string_view>
enum class StartupSurface { Viewer, AudioMixer };
StartupSurface StartupSurfaceFor(RunMode mode) noexcept;
bool RequiresVideoHost(RunMode mode) noexcept;
bool CanStartCapture(RunMode mode, bool videoAvailable,
                     bool audioAvailable) noexcept;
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
std::wstring_view AudioMixerSmokeAbsenceMarkers() noexcept;
struct SettingsModeRowLayout { RECT combo{}; RECT help{}; RECT start{}; RECT cancel{}; };
SettingsModeRowLayout CalculateSettingsModeRowLayout(UINT dpi) noexcept;
bool SettingsModeHelpVisible(RunMode) noexcept;
struct CaptureAudioRowLayout { RECT combo{}; RECT help{}; };
CaptureAudioRowLayout CalculateCaptureAudioRowLayout(UINT dpi) noexcept;
struct CaptureAudioWarningLayout { RECT audioOnly{}; RECT videoAndAudio{}; };
CaptureAudioWarningLayout CalculateCaptureAudioWarningLayout(UINT dpi) noexcept;
struct SettingsWindowBehaviorLayout {
  RECT relativeWarning{};
  RECT borderless{};
  RECT snap{};
  RECT saveLog{};
  RECT showConsole{};
};
SettingsWindowBehaviorLayout CalculateSettingsWindowBehaviorLayout(UINT dpi) noexcept;
