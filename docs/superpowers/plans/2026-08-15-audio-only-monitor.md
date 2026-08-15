# Audio-Only Low-Latency Monitor Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a selectable audio-only mode, compact mixer, non-blocking spectrum and latency diagnostics, and bounded shared logs while preserving the existing lowest-latency audio and video paths.

**Architecture:** A single executable selects either the existing video-and-audio composition or a new DirectShow audio-only graph. Both modes reuse `AudioCaptureCallback`, the single `PcmRingBuffer`, `DriftResampler`, and `WasapiRenderer`; live controls are atomic snapshots, spectrum data is lossy diagnostics, and disk logging never runs on a real-time callback or renderer thread.

**Tech Stack:** C++20, Win32, DirectShow, WASAPI/IAudioClient3, fixed-size FFT, CMake, CTest, MSVC x64 Release `/W4`.

## Global Constraints

- The only playback route is DirectShow PCM callback → channel/gain processing → existing `PcmRingBuffer` → optional existing `DriftResampler` → existing `WasapiRenderer`.
- Keep exactly one playback PCM ring buffer; do not add a second playback queue or a full-packet PCM copy.
- Do not wait, allocate, perform file I/O, run FFT, or acquire a new mutex in `AudioCaptureCallback::SampleCB` or the WASAPI render loop.
- Diagnostics are lossy: discard spectrum/log observations before delaying playback.
- Audio-only mode must not connect a video pin or create a video callback, decoder, D3D11 device, swapchain, or preview window.
- Existing video-and-audio mode retains its callback → latest-frame → upload → `VideoProcessorBlt` → `Present` path.
- Input contract for v1 is 48 kHz, 16-bit, stereo PCM; do not add a 44.1 kHz input resampler.
- A checked existing `Diagnostics/SaveLog` setting enables one shared session log; unchecked means no log file.
- Log policy is 2 MB per part, at most 5 files, at most 7 days, and approximately 10 MB total.
- Never claim measured end-to-end latency from the app-only estimate.

---

### Task 0: Stabilize the v1.1.0 Baseline

**Files:**
- Verify: all current modified/untracked v1.1.0 port files
- Verify: `docs/superpowers/specs/2026-08-15-audio-only-monitor-design.md`

**Interfaces:**
- Consumes: current `refactor/split-file` working tree and commit `b35b2e9`
- Produces: one clean baseline commit containing the already reviewed v1.1.0 port, with the audio-only design commit retained separately

- [ ] **Step 1: Inspect the current changes without modifying them**

Run:

```powershell
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer status --short
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer diff --stat
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer diff --check
```

Expected: only the previously reviewed v1.1.0 port and its plan/output-layout test files are dirty; `diff --check` exits 0.

- [ ] **Step 2: Run the full baseline verifier**

Run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1 -SkipConfigure
```

Then locate bundled CTest and run:

```powershell
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath
$ctest = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe'
& $ctest --test-dir build-refactor -C Release --output-on-failure
```

Expected: Release application builds and all existing tests pass.

- [ ] **Step 3: Commit only the existing v1.1.0 port**

Run `git diff --name-only` and explicitly stage those files plus `src/video/OutputLayout.*`, `tests/OutputLayoutTests.cpp`, and `docs/superpowers/plans/2026-08-15-v1.1.0-modular-port.md`. Do not amend `b35b2e9`.

```powershell
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer commit -m "feat: port v1.1.0 behavior to modular architecture"
```

Expected: `git status --short` is empty before audio-only implementation starts.

### Task 1: Persist Execution Mode and Mixer Settings

**Files:**
- Modify: `src/app/AppTypes.h`
- Modify: `src/config/AppSettings.h`
- Modify: `src/config/SettingsStore.cpp`
- Modify: `tests/SettingsRoundTrip.cpp`

**Interfaces:**
- Consumes: existing `AppSettings`, INI load/save helpers, `kMaximumVolumePercent`
- Produces: `enum class RunMode { VideoAndAudio, AudioOnly };`, `enum class AudioChannelMode { Stereo, Mono, LeftToBoth, RightToBoth, Swap };`, and persisted settings fields

Required fields:

```cpp
RunMode runMode = RunMode::VideoAndAudio;
int leftVolumePercent = 100;
int rightVolumePercent = 100;
AudioChannelMode channelMode = AudioChannelMode::Stereo;
bool audioMuted = false;
int audioOnlyHelpVersionSeen = 0;
```

- [ ] **Step 1: Write failing legacy-default and round-trip tests**

Extend `tests/SettingsRoundTrip.cpp` with a fresh empty INI assertion:

```cpp
const AppSettings legacy = LoadSettingsFrom(emptySettings.Path());
REQUIRE(legacy.runMode == RunMode::VideoAndAudio);
REQUIRE(legacy.leftVolumePercent == 100);
REQUIRE(legacy.rightVolumePercent == 100);
REQUIRE(legacy.channelMode == AudioChannelMode::Stereo);
REQUIRE(!legacy.audioMuted);
REQUIRE(legacy.audioOnlyHelpVersionSeen == 0);
```

Set non-default audio-only values in the existing round-trip fixture and include them in `AssertEqual`. Retain assertions that video preset, format, FPS, pixel-perfect, and window fields survive the round trip.

- [ ] **Step 2: Verify the settings test fails for missing fields**

Run:

```powershell
cmake --build build-refactor --config Release --target SettingsRoundTripTests
```

Expected: compile failure because the new enums/settings fields do not exist.

- [ ] **Step 3: Add enums, defaults, and stable INI values**

Use these INI keys and values:

```text
[General]
RunMode=VideoAndAudio|AudioOnly
AudioOnlyHelpVersionSeen=0

[Audio]
LeftVolume=0..200
RightVolume=0..200
ChannelMode=Stereo|Mono|LeftToBoth|RightToBoth|Swap
Muted=0|1
```

Clamp channel volumes to `0..kMaximumVolumePercent`. Unknown values fall back to the defaults above. Loading and saving audio-only settings must not conditionally omit or rewrite video keys.

- [ ] **Step 4: Run focused and complete settings tests**

Run the build command from Step 2 and:

```powershell
& $ctest --test-dir build-refactor -C Release -R SettingsRoundTripTests --output-on-failure
```

Expected: pass.

- [ ] **Step 5: Commit**

```powershell
git add src/app/AppTypes.h src/config/AppSettings.h src/config/SettingsStore.cpp tests/SettingsRoundTrip.cpp
git commit -m "feat: persist audio-only mixer settings"
```

### Task 2: Bound the Shared Diagnostic Logger

**Files:**
- Modify: `src/diagnostics/Logger.h`
- Modify: `src/diagnostics/Logger.cpp`
- Modify: `tests/LoggerTests.cpp`

**Interfaces:**
- Consumes: `LogDirectory()`, existing `Logger::Open(bool)`, `Logger::Print`, and `Diagnostics/SaveLog`
- Produces: bounded rotation and retention inside the same `Logger` API; no caller needs a second log setting

Private constants and helpers:

```cpp
static constexpr uint64_t kMaximumPartBytes = 2ull * 1024 * 1024;
static constexpr size_t kMaximumLogFiles = 5;
static constexpr uint64_t kMaximumTotalBytes = 10ull * 1024 * 1024;
static constexpr int kMaximumAgeDays = 7;

bool OpenPartLocked();
bool RotateIfNeededLocked(size_t incomingUtf8Bytes);
void PruneLogsLocked();
```

Use `LowLatencyCapture_YYYYMMDD_HHMMSS.log` for the first part and `LowLatencyCapture_YYYYMMDD_HHMMSS_part02.log` for subsequent parts.

- [ ] **Step 1: Write failing behavior tests**

Extend the temporary LocalAppData tests to assert:

```cpp
Logger disabled;
REQUIRE(disabled.Open(false));
disabled.Print(stderr, L"not-saved\n");
disabled.Close();
REQUIRE(LogFiles(localAppData.LogDirectory()).empty());
```

Add test-only constructor limits rather than writing 2 MB repeatedly:

```cpp
LoggerLimits limits{128, 3, 300, std::chrono::hours(24 * 7)};
Logger rotating(limits);
```

Assert timestamp naming, rotation before exceeding 128 bytes, deletion of an 8-day-old file, maximum three files, and deletion oldest-first when total size exceeds 300 bytes.

- [ ] **Step 2: Verify the logger tests fail**

```powershell
cmake --build build-refactor --config Release --target LoggerTests
```

Expected: compile failure because `LoggerLimits` and the limits constructor do not exist.

- [ ] **Step 3: Implement pruning and rotation behind the current API**

Define:

```cpp
struct LoggerLimits {
    uint64_t maximumPartBytes = 2ull * 1024 * 1024;
    size_t maximumFiles = 5;
    uint64_t maximumTotalBytes = 10ull * 1024 * 1024;
    std::chrono::hours maximumAge = std::chrono::hours(24 * 7);
};
```

`DefaultLogger()` uses defaults. Tests inject small values. Enumerate only files matching `LowLatencyCapture_*.log`; never delete `smoke-test.log` or unrelated user files. If pruning or opening fails, return/record failure without changing capture state.

Do not change the rule that real-time audio code must not call Logger. Rotation may retain the existing logger mutex because calls occur only on non-real-time threads.

- [ ] **Step 4: Run logger tests and full verifier**

```powershell
cmake --build build-refactor --config Release --target LoggerTests
& $ctest --test-dir build-refactor -C Release -R LoggerTests --output-on-failure
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1 -SkipConfigure
```

Expected: pass and no `/W4` warnings.

- [ ] **Step 5: Commit**

```powershell
git add src/diagnostics/Logger.h src/diagnostics/Logger.cpp tests/LoggerTests.cpp
git commit -m "feat: bound shared diagnostic logs"
```

### Task 3: Add Allocation-Free Stereo Mixing

**Files:**
- Create: `src/audio/AudioMixer.h`
- Create: `src/audio/AudioMixer.cpp`
- Create: `tests/AudioMixerTests.cpp`
- Modify: `src/audio/AudioRuntimeContext.h`
- Modify: `src/audio/WasapiRenderer.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: existing decoded stereo `int16_t` samples immediately before they are committed to the WASAPI output buffer
- Produces: a pure frame mixer and atomic live control block

Exact interfaces:

```cpp
struct AudioMixSnapshot {
    int masterPercent = 100;
    int leftPercent = 100;
    int rightPercent = 100;
    AudioChannelMode channelMode = AudioChannelMode::Stereo;
    bool muted = false;
};

struct AudioMixControls {
    std::atomic<int> masterPercent{100};
    std::atomic<int> leftPercent{100};
    std::atomic<int> rightPercent{100};
    std::atomic<AudioChannelMode> channelMode{AudioChannelMode::Stereo};
    std::atomic<bool> muted{false};
    AudioMixSnapshot Load() const;
};

struct AudioMixFrameResult { int16_t left; int16_t right; bool clipped; };
AudioMixFrameResult MixStereoFrame(int16_t left, int16_t right,
                                   const AudioMixSnapshot& settings);
```

Add `AudioMixControls& mixControls` and `std::atomic<uint64_t>& clippedFrames` to `AudioRuntimeContext`.

- [ ] **Step 1: Write failing table-driven mixer tests**

Use literal expected samples for Stereo, Mono, LeftToBoth, RightToBoth, Swap, mute, independent left/right 50%, master 200%, positive clipping, negative clipping, and `INT16_MIN + INT16_MAX` mono without overflow.

Example:

```cpp
REQUIRE(MixStereoFrame(1000, -2000,
    {100, 50, 200, AudioChannelMode::Swap, false}) ==
    AudioMixFrameResult{-1000, 2000, false});
```

- [ ] **Step 2: Verify the test target fails to configure/build**

Add the `AudioMixerTests` target to CMake, then build it. Expected: missing mixer symbols.

- [ ] **Step 3: Implement pure integer mixing**

Promote inputs to `int64_t`, perform channel mapping before gain, calculate `sample * master * channel / 10'000`, and saturate to `INT16_MIN..INT16_MAX`. `clipped` is true if either pre-saturation result is outside that range. `Load()` uses acquire loads once per WASAPI packet, not once per sample.

- [ ] **Step 4: Apply mixing in place at the existing render destination**

In `WasapiRenderer`, load one snapshot per writable WASAPI packet. Apply `MixStereoFrame` while copying/rendering the samples into the already existing destination buffer; do not allocate a new packet and do not add another ring pop. Increment `clippedFrames` once per clipped stereo frame with relaxed ordering.

Preserve a fast default branch: when master/left/right are 100, mode is Stereo, and mute is false, retain the existing sample write loop exactly.

- [ ] **Step 5: Run mixer, audio buffer, and full Release tests**

```powershell
cmake --build build-refactor --config Release --target AudioMixerTests AudioBufferTests LowLatencyCaptureViewer
& $ctest --test-dir build-refactor -C Release -R "AudioMixerTests|AudioBufferTests" --output-on-failure
```

Expected: pass; inspect the diff to confirm no additional `std::vector`, queue, `new`, wait, or mutex appears in the render packet loop.

- [ ] **Step 6: Commit**

```powershell
git add CMakeLists.txt src/audio/AudioMixer.h src/audio/AudioMixer.cpp src/audio/AudioRuntimeContext.h src/audio/WasapiRenderer.cpp tests/AudioMixerTests.cpp
git commit -m "feat: add allocation-free stereo mixer"
```

### Task 4: Add Non-Blocking Spectrum Sampling and FFT

**Files:**
- Create: `src/audio/SpectrumAnalyzer.h`
- Create: `src/audio/SpectrumAnalyzer.cpp`
- Create: `tests/SpectrumAnalyzerTests.cpp`
- Modify: `src/capture/AudioCaptureCallback.h`
- Modify: `src/capture/AudioCaptureCallback.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: input stereo PCM in `AudioCaptureCallback::SampleCB`
- Produces: lossy decimated samples and 24 normalized frequency bars for the UI

Exact public API:

```cpp
class SpectrumSampleTap {
public:
    static constexpr size_t kCapacity = 2048;
    void SetEnabled(bool enabled);
    void ObserveStereo(const int16_t* samples, size_t frames);
    size_t TakeLatest(std::span<float> monoOutput);
private:
    std::array<std::atomic<int16_t>, kCapacity> samples_{};
    std::atomic<uint64_t> writeSequence_{0};
    std::atomic<bool> enabled_{true};
};

inline constexpr size_t kSpectrumBarCount = 24;
std::array<float, kSpectrumBarCount> CalculateSpectrumBars(
    std::span<const float> samples, int sampleRate);
```

`ObserveStereo` averages L/R using 32-bit arithmetic, records every fourth 48 kHz frame (12 kHz visualization rate), performs no allocation, takes no lock, and never waits. `TakeLatest` copies at most the fixed caller-provided span and does not affect playback PCM.

- [ ] **Step 1: Write failing tests**

Test disabled tap yields zero samples, overflow retains the newest bounded data without blocking, input PCM remains byte-identical, and 100 Hz/1 kHz/5 kHz sine fixtures place their maximum energy in increasing bar indices. Expected magnitudes are bounded `0.0f..1.0f` literals/tolerances, not derived from the implementation.

- [ ] **Step 2: Verify RED**

Configure/build `SpectrumAnalyzerTests`; expected missing types/symbols.

- [ ] **Step 3: Implement the tap and fixed-size FFT**

Use precomputed Hann coefficients and fixed `std::array<std::complex<float>, 1024>` working storage inside `CalculateSpectrumBars`; no heap allocation. Map bins into 24 logarithmic bands from 40 Hz to 6 kHz. Normalize for display only. The UI calling thread owns FFT work storage.

- [ ] **Step 4: Inject the optional tap into the existing callback**

Change the factory signature to:

```cpp
ISampleGrabberCB* CreateAudioCaptureCallback(
    PcmRingBuffer& ring, AudioCaptureStats stats,
    std::atomic<uint64_t>& trackingStartMs,
    SpectrumSampleTap* spectrumTap = nullptr);
```

Call `ObserveStereo` before the existing `ring.Push`; never make ring push conditional on spectrum state. Video-and-audio mode may pass `nullptr` unless its UI later consumes the same spectrum.

- [ ] **Step 5: Run tests and inspect callback assembly-level risks**

Run `SpectrumAnalyzerTests`, `AudioBufferTests`, and Release build. Confirm `SampleCB` contains no Logger call, `std::vector`, allocation, FFT, mutex, wait, or retry loop.

- [ ] **Step 6: Commit**

```powershell
git add CMakeLists.txt src/audio/SpectrumAnalyzer.h src/audio/SpectrumAnalyzer.cpp src/capture/AudioCaptureCallback.h src/capture/AudioCaptureCallback.cpp tests/SpectrumAnalyzerTests.cpp
git commit -m "feat: add non-blocking audio spectrum diagnostics"
```

### Task 5: Track App-Internal Latency Statistics

**Files:**
- Create: `src/audio/AudioLatencyStats.h`
- Create: `src/audio/AudioLatencyStats.cpp`
- Create: `tests/AudioLatencyStatsTests.cpp`
- Modify: `src/audio/AudioRuntimeContext.h`
- Modify: `src/audio/WasapiRenderer.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: ring frames, resampler frames, WASAPI padding, 48 kHz rate, warmup and endpoint generation
- Produces: current/minimum/maximum/all-time average/recent-10-second average snapshots

Exact API:

```cpp
struct AudioLatencySnapshot {
    int64_t currentUs = -1;
    int64_t minimumUs = -1;
    int64_t maximumUs = -1;
    int64_t averageUs = -1;
    int64_t recentAverageUs = -1;
    uint64_t samples = 0;
};

class AudioLatencyStats {
public:
    void Reset(uint64_t nowMs, uint64_t warmupMs);
    void Observe(uint32_t ringFrames, uint32_t resamplerFrames,
                 uint32_t wasapiPaddingFrames, uint64_t nowMs);
    AudioLatencySnapshot Snapshot(uint64_t nowMs) const;
};
```

Use a fixed ten-element array of one-second `{sumUs,count}` buckets; no dynamic allocation. Convert frames with `frames * 1'000'000 / 48'000` using 64-bit integers.

- [ ] **Step 1: Write failing deterministic tests**

Test warmup exclusion, exact current/min/max/average for literal frame inputs, ten-second bucket expiry, reset, and output endpoint generation reset. Use injected `nowMs`, never wall-clock sleeps.

- [ ] **Step 2: Verify RED and implement the fixed-state accumulator**

Build the new test target, observe missing symbols, then implement only the API above.

- [ ] **Step 3: Observe once per WASAPI render wake**

Add `AudioLatencyStats& latencyStats` to `AudioRuntimeContext`. After successfully reading padding and before filling the output buffer, call `Observe` with atomically read ring/resampler/padding counts. Reset after a successful endpoint reopen. Do not log or format strings in this call.

- [ ] **Step 4: Run focused and full tests**

Run `AudioLatencyStatsTests`, `AudioBufferTests`, and the Release verifier. Expected: pass.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt src/audio/AudioLatencyStats.h src/audio/AudioLatencyStats.cpp src/audio/AudioRuntimeContext.h src/audio/WasapiRenderer.cpp tests/AudioLatencyStatsTests.cpp
git commit -m "feat: track audio path latency statistics"
```

### Task 6: Build an Explicit Audio-Only Capture Graph

**Files:**
- Create: `src/capture/AudioOnlyCaptureGraph.h`
- Create: `src/capture/AudioOnlyCaptureGraph.cpp`
- Create: `src/capture/CaptureModePolicy.h`
- Create: `src/capture/CaptureModePolicy.cpp`
- Create: `tests/CaptureModePolicyTests.cpp`
- Modify: `src/capture/CaptureGraph.h`
- Modify: `src/capture/CaptureGraph.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: existing `CaptureGraph`, device lookup, pin helpers, `AudioCaptureCallback`, ring/stats/tap, stop event
- Produces: an audio-only graph runner that never requests video resources

Policy API:

```cpp
struct CaptureModePlan {
    bool connectVideo = true;
    bool connectAudio = true;
    bool createRenderer = true;
};
CaptureModePlan PlanForRunMode(RunMode mode);
```

Runtime API:

```cpp
struct AudioOnlyCaptureRuntime {
    const AppSettings& settings;
    PcmRingBuffer& ring;
    AudioCaptureStats stats;
    std::atomic<uint64_t>& trackingStartMs;
    SpectrumSampleTap& spectrumTap;
    HANDLE stopEvent;
    std::wstring& activeCaptureDeviceName;
    std::wstring& activeCaptureAudioDeviceName;
};
bool RunAudioOnlyCapture(AudioOnlyCaptureRuntime& runtime);
```

- [ ] **Step 1: Write failing policy tests**

Assert `VideoAndAudio` returns all true and `AudioOnly` returns `{false,true,false}`. This catches a future accidental video connection or renderer creation decision.

- [ ] **Step 2: Verify RED and implement the policy**

Build `CaptureModePolicyTests`, observe missing symbols, implement the literal policy, and rerun to pass.

- [ ] **Step 3: Extract shared audio-branch construction from `CaptureGraphRuntime.cpp`**

Add a shared `CaptureGraph::ConnectPcmAudioBranch(...)` method that owns creation of Sample Grabber, requested 48 kHz stereo media type, null renderer, callback attachment, allocator reporting, and cleanup handles. Both existing combined mode and `AudioOnlyCaptureGraph` call this method. Do not duplicate COM setup.

- [ ] **Step 4: Implement the audio-only runner**

Select the configured separate audio filter when present; otherwise use the selected capture filter's audio pin. Do not call `FindOutputPinByMajorType(...MEDIATYPE_Video...)`. Run the graph, wait only on `stopEvent`, stop it, set callback to null before releasing it, and release COM resources in reverse ownership order.

- [ ] **Step 5: Verify no video dependencies**

Build the audio-only source in a dedicated test/library target that does not link `D3D11Renderer.cpp`, `CompressedDecoder.cpp`, `LatestVideoFrame.cpp`, or `VideoCaptureCallback.cpp`. Expected: link succeeds. Run policy and existing capture-related tests.

- [ ] **Step 6: Commit**

```powershell
git add CMakeLists.txt src/capture/AudioOnlyCaptureGraph.h src/capture/AudioOnlyCaptureGraph.cpp src/capture/CaptureModePolicy.h src/capture/CaptureModePolicy.cpp src/capture/CaptureGraph.h src/capture/CaptureGraph.cpp src/capture/CaptureGraphRuntime.cpp tests/CaptureModePolicyTests.cpp
git commit -m "feat: add audio-only DirectShow graph"
```

### Task 7: Add the Mixer Window, Help, and Diagnostics UI

**Files:**
- Create: `src/ui/AudioMixerWindow.h`
- Create: `src/ui/AudioMixerWindow.cpp`
- Create: `src/ui/AudioOnlyHelp.h`
- Create: `src/ui/AudioOnlyHelp.cpp`
- Create: `src/ui/AudioMixerState.h`
- Create: `tests/AudioMixerUiPolicyTests.cpp`
- Modify: `src/app.rc`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `AppSettings`, `AudioMixControls`, `SpectrumSampleTap`, `AudioLatencyStats`, existing audio atomics and endpoint names
- Produces: a minimizable modeless mixer window and first-use help result

Runtime API:

```cpp
struct AudioMixerRuntime {
    AppSettings& settings;
    AudioMixControls& controls;
    SpectrumSampleTap& spectrumTap;
    AudioLatencyStats& latencyStats;
    std::atomic<bool>& running;
    std::atomic<bool>& restartToSettings;
    // References to existing packet, queue, padding, underrun, overrun,
    // drift, peak and clipping atomics are listed explicitly in the header.
};

HWND CreateAudioMixerWindow(HINSTANCE instance, AudioMixerRuntime& runtime);
bool ShowAudioOnlyHelp(HINSTANCE instance, HWND owner,
                       int currentHelpVersion, int& versionSeen);
```

Use control IDs declared in the UI header, not `main.cpp`. `Tab` toggles diagnostics. `WM_SIZE/SIZE_MINIMIZED` calls `spectrumTap.SetEnabled(false)`; restore enables it. A 50 ms UI timer performs `TakeLatest`, FFT, bar smoothing, peak paint and diagnostics refresh. It never writes playback state except user control changes.

- [ ] **Step 1: Write failing pure UI policy tests**

Extract/test `ShouldShowAudioOnlyHelp(runMode, versionSeen, currentVersion)` and `SpectrumEnabledForWindowState(isMinimized)`. Assert help only for AudioOnly when the stored version is lower and spectrum is disabled exactly while minimized.

- [ ] **Step 2: Verify RED and implement policy helpers**

Build `AudioMixerUiPolicyTests`, then implement the pure helpers until green.

- [ ] **Step 3: Implement help content**

The dialog must explicitly state preview removal does not guarantee lower audio latency; app estimates exclude capture-card/ADC/DAC/speaker delay; 10 ms can underrun; >100% can clip. Include `다시 표시하지 않음` and a settings-screen help button.

- [ ] **Step 4: Implement mixer controls and painting**

Create master/left/right sliders with ranges 0..200, mute button, five-mode combo, device/status labels, left/right peak meters, clip indicator, 24 spectrum bars, settings button, and exit button. Default client size must fit at 100% DPI; use DPI-aware sizing consistent with the existing settings window.

- [ ] **Step 5: Implement Tab diagnostics and reset**

Render all fields from Design §8. Label the metric `앱 내부 추정 지연`. The reset button calls `latencyStats.Reset(GetTickCount64(), 2000)`. Do not claim or label it end-to-end latency.

- [ ] **Step 6: Build and manually exercise the window without hardware capture**

Add a UI smoke mode that opens the mixer with synthetic atomic values and exits after ten seconds. Verify minimize/restore, Tab, sliders, help, DPI, and no D3D11 initialization in logs.

- [ ] **Step 7: Commit**

```powershell
git add CMakeLists.txt src/app.rc src/ui/AudioMixerWindow.h src/ui/AudioMixerWindow.cpp src/ui/AudioOnlyHelp.h src/ui/AudioOnlyHelp.cpp src/ui/AudioMixerState.h tests/AudioMixerUiPolicyTests.cpp
git commit -m "feat: add audio-only mixer and diagnostics UI"
```

### Task 8: Compose Audio-Only Mode in the Application

**Files:**
- Modify: `src/app/ApplicationState.h`
- Modify: `src/app/Application.h`
- Modify: `src/app/Application.cpp`
- Modify: `src/ui/SettingsDialogState.h`
- Modify: `src/ui/SettingsDialog.cpp`
- Modify: `src/main.cpp`
- Modify: `tests/ApplicationTests.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: all Tasks 1–7 APIs
- Produces: single-executable mode selection and correct ownership/start/stop ordering

Application state owns one instance each of `AudioMixControls`, `SpectrumSampleTap`, `AudioLatencyStats`, peak/clipping atomics, and a manual-reset stop event wrapper. These objects outlive capture and WASAPI threads.

- [ ] **Step 1: Write failing application policy tests**

Extend `ApplicationTests` with:

```cpp
REQUIRE(StartupSurfaceFor(RunMode::VideoAndAudio) == StartupSurface::Viewer);
REQUIRE(StartupSurfaceFor(RunMode::AudioOnly) == StartupSurface::AudioMixer);
REQUIRE(!RequiresVideoHost(RunMode::AudioOnly));
```

Also assert settings restart preserves `RunMode::AudioOnly` and force-settings still opens the common settings dialog.

- [ ] **Step 2: Verify RED and implement application policy helpers**

Keep these helpers in `LaunchOptions.cpp/.h` or a new small `ApplicationPolicy.cpp/.h`; do not bury testable decisions in `WndProc`.

- [ ] **Step 3: Add execution-mode controls to settings**

Place a two-option run-mode control in the essential section. In AudioOnly selection, hide/disable video resolution, pixel format, frame rate, presentation, scaling, pixel-perfect, relative size, borderless and snap controls while leaving their stored values untouched. Continue showing capture device, separate capture audio, output, buffer, drift, PCM and logging controls.

Probe the selected audio input for exact 48 kHz/16-bit/stereo PCM before enabling Start. A failed probe displays the input name and required format.

- [ ] **Step 4: Compose ownership and start order**

For AudioOnly:

```text
load settings
→ initialize controls/stats/tap
→ show first-use help if required
→ create mixer window
→ start WasapiRenderer
→ start AudioOnlyCaptureGraph thread
→ run UI loop
```

For shutdown/reopen settings:

```text
signal capture stop event
→ detach DirectShow callback inside capture thread
→ join capture thread
→ stop/join WasapiRenderer
→ close mixer window/resources
→ close Logger
```

If the current `WasapiRenderer` must start before capture to prime the endpoint, retain that proven order and document it in code; the key invariant is that state owners outlive both threads.

- [ ] **Step 5: Add ten-second non-real-time log summaries**

The mixer UI timer snapshots latency/error counters and calls Logger only every ten seconds. Record session mode at startup and final min/max/average, underrun/overrun/clipping summaries at shutdown. Never call Logger from `AudioCaptureCallback`, `PcmRingBuffer`, `DriftResampler`, or the WASAPI render loop.

- [ ] **Step 6: Run all automated verification**

```powershell
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1 -SkipConfigure
& $ctest --test-dir build-refactor -C Release --output-on-failure
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer diff --check
```

Expected: all tests pass and no warnings.

- [ ] **Step 7: Commit**

```powershell
git add CMakeLists.txt src/app/ApplicationState.h src/app/Application.h src/app/Application.cpp src/ui/SettingsDialogState.h src/ui/SettingsDialog.cpp src/main.cpp tests/ApplicationTests.cpp
git commit -m "feat: compose selectable audio-only mode"
```

### Task 9: Document, Review, and Hardware-Verify Latency

**Files:**
- Modify: `README.md`
- Modify: `README.ko.md`
- Modify: `BUILD_INFO.txt`
- Modify: `DESIGN.txt`
- Modify: `docs/release-notes-v1.1.0.md` only if the release remains v1.1.0; otherwise create the next-version release notes chosen before implementation
- Create: `docs/audio-only-latency-results.md`

**Interfaces:**
- Consumes: completed implementation and GC515/Line In hardware
- Produces: user instructions, measured comparison table, and independent review result

- [ ] **Step 1: Update user documentation**

Document the single-executable mode choice, mixer controls, Tab diagnostics, spectrum, logging checkbox/limits, 48 kHz Line In requirement, Windows `이 장치로 듣기` disabled, and the exact disclaimer that preview removal does not guarantee lower latency.

- [ ] **Step 2: Perform a code-based hot-path audit**

Compare the pre-feature commit with HEAD. Record counts and call sites for playback rings, `PcmRingBuffer::Push/Pop`, waits, allocations, Logger calls, FFT calls, video upload, `VideoProcessorBlt`, and `Present`. Required result: one playback ring; no new wait/allocation/log/FFT in real-time loops; video display still performs one upload, one blit and one real Present per displayed frame.

- [ ] **Step 3: Run the full Release verifier from a clean configure**

```powershell
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1 -BuildDirectory build-audio-only
$ctest = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe'
& $ctest --test-dir build-audio-only -C Release --output-on-failure
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer diff --check
```

Expected: Release build and every CTest pass.

- [ ] **Step 4: Run the hardware matrix**

For each row, use the same output endpoint and volume, run at least ten minutes, reset statistics after warmup, and record callback interval min/max/average, app-estimated latency min/max/average, underruns, overruns, late packets, CPU/GPU usage, and subjective result:

```text
GC515 USB audio | Video+Audio MJPEG | Shared | PCM 10 ms
GC515 USB audio | AudioOnly         | Shared | PCM 10 ms
GC515 USB audio | AudioOnly         | Exclusive | PCM 10 ms
GC515 3.5 mm → Line In | AudioOnly  | Shared | PCM 10 ms
GC515 3.5 mm → Line In | AudioOnly  | Exclusive | PCM 10 ms
```

If a row underruns, repeat at 15 ms and then 20 ms. Record unavailable device/mode combinations explicitly; do not invent measurements.

- [ ] **Step 5: Verify bounded logs**

Run with logs disabled and confirm no session file. Enable logs, generate repeated underruns in a controlled test, confirm summary throttling, timestamped parts, no PCM/FFT data, at most five matching files, and total size within the documented bound after restart pruning.

- [ ] **Step 6: Request independent code review**

Reviewer focus:

```text
Critical/Important/Minor findings
real-time callback and WASAPI thread safety
COM/callback/thread ownership
single playback ring and no full-packet extra copy
no logging/FFT/wait/allocation on real-time paths
audio-only graph has no video/D3D dependency
existing video hot path unchanged
log rotation cannot delete unrelated files
diagnostic latency labeling is accurate
```

Resolve findings inline, rerun focused tests, and request a final re-review.

- [ ] **Step 7: Commit documentation and measured results**

```powershell
git add README.md README.ko.md BUILD_INFO.txt DESIGN.txt docs
git commit -m "docs: document audio-only monitoring and latency results"
```

## Plan Self-Review Result

- Spec coverage: execution modes, help, 48 kHz input, mixer, independent channels, five channel modes, spectrum, latency statistics, shared bounded logs, errors, module boundaries, automated tests and GC515/Line In matrix are assigned to Tasks 1–9.
- Placeholder scan: no deferred implementation markers remain; hardware-unavailable results must be recorded explicitly rather than fabricated.
- Type consistency: `RunMode`, `AudioChannelMode`, `AudioMixControls`, `SpectrumSampleTap`, `AudioLatencyStats`, `AudioOnlyCaptureRuntime`, and `AudioMixerRuntime` are defined before their consumers.
- Hot-path check: the only new required steady-state work is one mix snapshot per WASAPI packet, conditional per-sample integer mixing when controls are non-default, decimated non-blocking diagnostic stores while visible, and fixed arithmetic for latency statistics. No playback queue, full-packet copy, FFT, Logger call, wait, allocation, or new mutex is permitted on the real-time paths.
