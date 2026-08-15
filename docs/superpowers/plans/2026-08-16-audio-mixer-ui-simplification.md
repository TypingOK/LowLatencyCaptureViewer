# Audio Mixer UI Simplification Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans for inline implementation. Independently review every completed task before advancing.

**Goal:** Remove the spectrum, replace sticky-looking L/R bars with numeric dBFS peaks, and make settings permanently expanded with a compact mode-help button.

**Architecture:** Pure UI policies own dBFS conversion and geometry. Production removes the entire spectrum observation chain. Settings use one full layout; mode only controls video-only visibility. Audio callback, one PCM ring, and WASAPI playback topology remain unchanged except for deleting spectrum observation.

**Tech Stack:** C++20, Win32, CMake/VS2022, CTest.

## Global constraints

- Exactly one playback PCM ring; no new queue/copy/thread/resampler/buffer.
- No callback wait/mutex/allocation/I/O/FFT/formatting; spectrum deletion must remove callback observation.
- dBFS conversion and text formatting are UI-only; existing WASAPI peak publication remains unchanged.
- Each task: failing focused test, implementation, Release focused/full tests as specified, commit, independent read-only subagent review, fix/re-review before advancing.

### Task 1: Always-expanded settings and compact mode help

**Files:** `src/ui/SettingsDialogState.h`, `src/ui/SettingsDialog.cpp`, `src/ui/AudioOnlyHelp.*`, `tests/ApplicationPolicyTests.cpp`.

- [ ] Add failing pure policy assertions for a single full settings layout and mode-help visibility.
- [ ] Remove `showAdvanced`, `advancedToggle`, its ID/control/command/layout branches, compact size, and compact coordinates.
- [ ] Keep one full window size/layout; AudioOnly hides video-only controls only.
- [ ] Place a 24x24 `?` beside run mode without intersecting combo/start/cancel.
- [ ] Manual help explains both modes and uses `AudioOnlyHelpInvocation::Manual`.
- [ ] Build focused targets, run focused CTests, commit, independent review.

### Task 2: Remove spectrum end-to-end

**Files:** `CMakeLists.txt`, `src/audio/SpectrumAnalyzer.*`, `src/capture/AudioCaptureCallback.*`, `src/capture/PcmAudioBranch.*`, `src/capture/AudioOnlyCaptureGraph.*`, `src/app/Application*`, `src/ui/AudioMixerWindow.*`, relevant tests.

- [ ] Add/adjust boundary tests to require no spectrum source, runtime member, callback argument, or `ObserveStereo` call.
- [ ] Remove mixer spectrum state/paint/timer work and layout rectangle.
- [ ] Remove tap from callback and graph/runtime construction; keep unconditional ring Push.
- [ ] Remove analyzer source and test target from CMake; delete analyzer files/tests only after references reach zero.
- [ ] Build full Release, run all remaining CTests, source-search absence, commit, independent latency-focused review.

### Task 3: Numeric instantaneous L/R dBFS and compact mixer

**Files:** `src/ui/AudioMixerUiPolicy.*`, `src/ui/AudioMixerWindow.cpp`, `tests/AudioMixerUiPolicyTests.cpp`.

- [ ] Add failing tests for `PeakToDbfs`: zero→negative infinity, 32768→0 dBFS, monotonic/bounded intermediate values, and warning threshold at -3 dBFS.
- [ ] Add failing 96/144 DPI minimum/default/large layout tests with numeric peak and clip rectangles nonintersecting and inside client.
- [ ] Implement UI-only conversion and `L/R %.1f dBFS`/`-∞ dBFS` formatting.
- [ ] Remove painted meter bars; color numeric peak warning/clip state through static-control color handling.
- [ ] Reduce default/minimum mixer height and let diagnostics expansion fit without overlap.
- [ ] Build focused/application targets, run focused/full CTests, commit, independent UI review.

### Task 4: Documentation and final verification

**Files:** `README.md`, `README.ko.md`, `BUILD_INFO.txt`, design/plan status.

- [ ] Document no spectrum, numeric instantaneous dBFS peaks, always-expanded settings, and compact `?` mode help.
- [ ] Fresh configure/build in a new `build-audio-mixer-simple-final` directory and run all CTests.
- [ ] Run UI smoke and confirm forbidden video/MF/D3D markers.
- [ ] Audit one ring, callback direct Push, no spectrum/FFT, unchanged WASAPI topology and video Upload/Blt/Present.
- [ ] Commit and request cumulative independent review; resolve Critical/Important before user hardware handoff.
