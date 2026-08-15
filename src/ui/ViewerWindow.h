#pragma once

#include "config/AppSettings.h"
#include "ui/ViewerWindowState.h"
#include <atomic>

inline constexpr UINT WM_TOGGLE_RUNTIME_OSD = WM_APP + 91;
inline constexpr UINT WM_OPEN_SETTINGS = WM_APP + 92;
inline constexpr UINT WM_RESTORE_ONE_TO_ONE = WM_APP + 93;

void InitializeViewerWindow(AppSettings& settings, ViewerWindowState& state,
                            std::atomic<bool>& fullscreen,
                            std::atomic<uint64_t>& outputConfigurationGeneration,
                            std::atomic<TransientHudContent>& transientHudContent,
                            std::atomic<uint64_t>& volumeHudUntilMs,
                            std::atomic<uint64_t>& overlayGeneration);
void ResetWindowSnapState();
UINT EffectiveMonitorDpi(HMONITOR monitor, HWND fallbackWindow);
SIZE DesiredClientPixelsForMonitor(HMONITOR monitor);
SIZE InitialClientPixelsForMonitor(HMONITOR monitor);
SIZE DesiredWindowOuterSize(HWND hwnd, HMONITOR monitor, UINT dpi);
void NormalizeWindowSize(HWND hwnd, bool clampToWorkArea);
void RememberRelativeScaleFromWindow(HWND hwnd);
void ApplyRelativeSizeForMonitor(HWND hwnd, HMONITOR monitor,
                                 const POINT& cursor, RECT& movingRect);
bool RestoredWindowOrigin(const SIZE& outerSize, POINT& origin);
void PersistWindowPosition(HWND hwnd);
void ApplyWindowEdgeSnap(HWND hwnd, RECT& movingRect);
void ConstrainWindowRectToVideoAspect(HWND hwnd, RECT& sizingRect,
                                      UINT sizingEdge);
LRESULT BorderlessHitTest(HWND hwnd, LPARAM lParam);
LRESULT CALLBACK VideoHostSubclassProc(HWND hwnd, UINT message,
                                       WPARAM wParam, LPARAM lParam,
                                       UINT_PTR subclassId,
                                       DWORD_PTR referenceData);
void ToggleFullscreen(HWND hwnd, bool automaticStartup = false, bool updateOutput = true);
bool SelectedResolutionMatchesMonitor(HMONITOR monitor);
void RestoreOneToOneWindow(HWND hwnd);
