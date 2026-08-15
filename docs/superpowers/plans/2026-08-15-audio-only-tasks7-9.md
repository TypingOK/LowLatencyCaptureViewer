# Audio-Only Monitor Tasks 7-9 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Finish the audio-only mixer UI, application composition, documentation, and verification without increasing the existing audio playback latency path.

**Architecture:** The single existing DirectShow callback -> `PcmRingBuffer` -> optional `DriftResampler` -> `WasapiRenderer` topology remains authoritative. UI diagnostics consume fixed atomic snapshots on the UI thread, logging runs only on non-real-time threads, and audio-only dispatch avoids every video/D3D object. Tasks run strictly in order with an independent review gate after each task.

**Tech Stack:** C++20, Win32, DirectShow, WASAPI, CMake/MSBuild, CTest.

**Execution Mode:** Implement each task inline in the primary session, then
request an independent subagent review. Complete any fix/re-review loop before
starting the next task.

## Global Constraints

- Minimum audio latency is the highest-priority acceptance rule.
- Keep exactly one playback `PcmRingBuffer`.
- Add no playback PCM queue, whole-packet PCM copy, playback thread, input resampler, or automatic buffer increase.
- `AudioCaptureCallback::SampleCB` may contain no wait, mutex, allocation, file I/O, FFT, formatting, or retry loop.
- The WASAPI packet loop may contain no allocation, file I/O, FFT, or new wait.
- Diagnostics are lossy and must yield immediately to playback.
- Channel mapping and gain remain in the existing WASAPI `temp` buffer.
- UI latency reset uses `AudioLatencyStats::RequestReset`; only the render thread mutates accumulator state.
- `VideoAndAudio` behavior and its one-upload/one-blit/one-real-Present hot path must remain unchanged.
- Hardware measurements are user-run. Until logs are supplied, write `사용자 측정 대기` and make no numeric hardware-latency claim.
- There is no Task 10.

---

### Task 7: Add the Mixer, Help, Diagnostics, Peaks, and UI Smoke Mode

**Files:**
- Create: `src/audio/AudioMeterState.h`
- Create: `src/ui/AudioMixerUiPolicy.h`
- Create: `src/ui/AudioMixerUiPolicy.cpp`
- Create: `src/ui/AudioMixerWindow.h`
- Create: `src/ui/AudioMixerWindow.cpp`
- Create: `src/ui/AudioOnlyHelp.h`
- Create: `src/ui/AudioOnlyHelp.cpp`
- Create: `tests/AudioMixerUiPolicyTests.cpp`
- Modify: `src/audio/AudioRuntimeContext.h`
- Modify: `src/audio/WasapiRenderer.cpp`
- Modify: `src/capture/AudioOnlyCaptureGraph.cpp`
- Modify: `src/app/ApplicationState.h`
- Modify: `src/app/Application.h`
- Modify: `src/app/LaunchOptions.cpp`
- Modify: `src/app/Application.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `AppSettings`, `AudioMixControls`, `SpectrumSampleTap`, `AudioLatencyStats`, existing audio diagnostic atomics and endpoint names.
- Produces:

```cpp
struct AudioMeterState {
    std::atomic<bool> enabled{false};
    std::atomic<uint16_t> leftPeak{0};
    std::atomic<uint16_t> rightPeak{0};
};

struct AudioMixerRuntime {
    AppSettings& settings;
    AudioMixControls& controls;
    SpectrumSampleTap& spectrumTap;
    AudioMeterState& meters;
    AudioLatencyStats& latencyStats;
    std::atomic<bool>& running;
    std::atomic<bool>& restartToSettings;
    // Explicit references to existing capture, ring, resampler, WASAPI,
    // underrun, overrun, late-packet, drift, and clipping atomics.
};

bool ShouldShowAudioOnlyHelp(RunMode mode, int versionSeen,
                             int currentVersion) noexcept;
bool SpectrumEnabledForWindowState(bool minimized) noexcept;
HWND CreateAudioMixerWindow(HINSTANCE instance,
                            AudioMixerRuntime& runtime);
bool ShowAudioOnlyHelp(HINSTANCE instance, HWND owner,
                       int currentVersion, int& versionSeen);
```

- [ ] **Step 1: Add failing pure policy and launch-option tests**

Create `AudioMixerUiPolicyTests` with literal assertions:

```cpp
REQUIRE(ShouldShowAudioOnlyHelp(RunMode::AudioOnly, 0, 1));
REQUIRE(!ShouldShowAudioOnlyHelp(RunMode::VideoAndAudio, 0, 1));
REQUIRE(!ShouldShowAudioOnlyHelp(RunMode::AudioOnly, 1, 1));
REQUIRE(SpectrumEnabledForWindowState(false));
REQUIRE(!SpectrumEnabledForWindowState(true));
```

Extend `ApplicationTests` so parsing
`L"--audio-mixer-smoke-test"` sets a new
`LaunchOptions::audioMixerSmokeTest` flag and does not set the video smoke
flags.

- [ ] **Step 2: Run RED tests**

Run:

```powershell
cmake --build build-refactor --config Release --target AudioMixerUiPolicyTests ApplicationTests
```

Expected: compilation fails because the policy API and launch flag do not yet
exist.

- [ ] **Step 3: Implement the policy, meter state, and stale-name fix**

Implement the two pure policy functions exactly as the Step 1 truth table.
Add `AudioMeterState` to `ApplicationState` and as a required reference in
`AudioRuntimeContext`.

In `RunAudioOnlyCapture`, clear `activeCaptureDeviceName` before opening a
configured separate capture-audio filter. Set
`activeCaptureAudioDeviceName` from that filter. The built-in audio-pin path
continues assigning both names from the capture filter.

- [ ] **Step 4: Publish peaks without changing playback topology**

In `WasapiRenderer`, load `meters.enabled` once per writable packet. While the
existing channel-mixing loop is already visiting frames, accumulate absolute
left/right maxima in that same loop. If mixing is bypassed but meters are
enabled, scan the already populated `temp[0..got*2)` once without copying it.
Publish two relaxed `uint16_t` atomics after the scan. Do not allocate, wait,
log, or touch the ring.

Add deterministic `AudioMixerTests` coverage for the pure absolute-peak helper,
including `INT16_MIN -> 32768`, silence, asymmetric stereo, and disabled state.

- [ ] **Step 5: Implement versioned help**

Create a modal Win32 help dialog containing these exact claims:

```text
오디오 전용 모드는 영상 프리뷰를 만들지 않지만 오디오 지연 감소를 보장하지 않습니다.
앱 내부 추정 지연에는 캡처보드, ADC, DAC, 스피커 내부 지연이 포함되지 않습니다.
PCM 10 ms는 장치에 따라 underrun이 발생할 수 있습니다.
Shared/Exclusive의 결과는 출력 장치에 따라 다릅니다.
100% 초과 증폭은 클리핑을 일으킬 수 있습니다.
```

The dialog updates `versionSeen` only when the user selects
`다시 표시하지 않음`. The mixer always exposes a Help button.

- [ ] **Step 6: Implement the modeless mixer window**

Build controls programmatically in `AudioMixerWindow.cpp`; keep IDs in its
header. Provide master/left/right 0..200 sliders, mute, five channel modes,
device/status text, stereo peaks, clip indicator, 24 spectrum bars, Tab hint,
settings, help, reset, and exit.

Use a 50 ms timer. The timer reads atomic snapshots, calls `TakeLatest` and
`CalculateSpectrumBars` on fixed UI-owned arrays, smooths display values,
formats diagnostics on the UI thread, and invalidates only required regions.

`WM_SIZE/SIZE_MINIMIZED` sets both `spectrumTap.SetEnabled(false)` and
`meters.enabled=false`; restore reenables both. `Tab` expands/collapses the
diagnostic panel. Reset calls:

```cpp
runtime.latencyStats.RequestReset(GetTickCount64(), 2000);
```

Slider/mute/channel changes update `AppSettings` and `AudioMixControls` only;
they do not restart capture or WASAPI.

- [ ] **Step 7: Add UI-only smoke mode**

Parse `--audio-mixer-smoke-test`. Before normal viewer construction, create
owned synthetic atomics and an `AudioMixerRuntime`, open the mixer, update
representative values on its normal timer, and close after ten seconds. The
branch must not call `RunCaptureGraph`, `RunAudioOnlyCapture`, or initialize
D3D11.

- [ ] **Step 8: Run Task 7 verification**

```powershell
cmake --build build-refactor --config Release --target AudioMixerUiPolicyTests AudioMixerTests ApplicationTests LowLatencyCaptureViewer
& $ctest --test-dir build-refactor -C Release -R "AudioMixerUiPolicyTests|AudioMixerTests|ApplicationTests" --output-on-failure
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1 -SkipConfigure
& $ctest --test-dir build-refactor -C Release --output-on-failure
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer diff --check
```

Manually run `--audio-mixer-smoke-test` and inspect its output for absence of
video/D3D initialization.

- [ ] **Step 9: Commit and independently review Task 7**

```powershell
git add CMakeLists.txt src/audio src/capture/AudioOnlyCaptureGraph.cpp src/ui src/app tests
git commit -m "feat: add audio-only mixer diagnostics UI"
```

The reviewer must inspect callback/WASAPI hot paths, timer/thread boundaries,
peak cost, minimize behavior, DPI layout, reset API, and the stale device-name
fix. Resolve every Critical/Important finding and request a scoped re-review
before Task 8.

---

### Task 8: Compose Selectable Audio-Only Mode in the Application

**Files:**
- Create: `src/app/ApplicationPolicy.h`
- Create: `src/app/ApplicationPolicy.cpp`
- Create: `tests/ApplicationPolicyTests.cpp`
- Modify: `src/app/ApplicationState.h`
- Modify: `src/app/Application.h`
- Modify: `src/app/Application.cpp`
- Modify: `src/main.cpp`
- Modify: `src/ui/SettingsDialogState.h`
- Modify: `src/ui/SettingsDialog.cpp`
- Modify: `src/capture/DeviceEnumerator.h`
- Modify: `src/capture/DeviceEnumerator.cpp`
- Modify: `src/capture/AudioOnlyCaptureGraph.h`
- Modify: `src/capture/AudioOnlyCaptureGraph.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: all completed Tasks 1-7 APIs.
- Produces:

```cpp
enum class StartupSurface { Viewer, AudioMixer };
StartupSurface StartupSurfaceFor(RunMode mode) noexcept;
bool RequiresVideoHost(RunMode mode) noexcept;

struct ExactPcmProbeResult {
    bool available = false;
    HRESULT result = E_FAIL;
    std::wstring deviceName;
};

ExactPcmProbeResult ProbeExactCapturePcm(
    const std::wstring& captureDeviceId,
    const std::wstring& captureAudioDeviceId);
```

- [ ] **Step 1: Add failing application policy tests**

```cpp
REQUIRE(StartupSurfaceFor(RunMode::VideoAndAudio) == StartupSurface::Viewer);
REQUIRE(StartupSurfaceFor(RunMode::AudioOnly) == StartupSurface::AudioMixer);
REQUIRE(RequiresVideoHost(RunMode::VideoAndAudio));
REQUIRE(!RequiresVideoHost(RunMode::AudioOnly));
```

Extend settings round-trip assertions to prove switching `runMode` never
changes stored resolution, pixel format, frame rate, presentation, scaling,
pixel-perfect, or window fields.

- [ ] **Step 2: Run RED tests and implement pure policy**

Build `ApplicationPolicyTests`; expect missing symbols. Implement only the
literal mapping above and rerun it green.

- [ ] **Step 3: Add mode controls and exact PCM preflight**

Add the two-option run-mode control to the essential settings section. When
AudioOnly is selected, hide/disable video resolution, pixel format, frame rate,
presentation, scaling, pixel-perfect, relative size, borderless, and snap
controls without changing `AppSettings` values.

Implement `ProbeExactCapturePcm` by selecting the same effective source used by
`RunAudioOnlyCapture`, enumerating its audio output media types, and accepting
only `IsExactCapturePcmMediaType`. Do not duplicate the format predicate. Keep
Start disabled until the probe succeeds; show the device name and
`48 kHz / 16-bit / stereo PCM required` on failure.

- [ ] **Step 4: Add owned stop-event and audio-only runtime state**

Use a small RAII manual-reset event owner in application state. The stop event,
single ring, controls, spectrum tap, meter state, latency stats, strings, and
counters must outlive both worker threads. Do not add a second ring to
`AudioOnlyCaptureRuntime`.

- [ ] **Step 5: Dispatch the correct startup surface and graph**

Refactor `RunApplication` around `StartupSurfaceFor`:

- VideoAndAudio executes the existing viewer initialization and
  `RunCaptureGraph` path unchanged.
- AudioOnly shows versioned help, creates `AudioMixerWindow`, starts the same
  `WasapiRenderer`, then starts one thread calling `RunAudioOnlyCapture`.
- AudioOnly never creates `videoHost`, a video callback, compressed decoder,
  D3D11 renderer, swapchain, or viewer window.

Add mode-specific failure text. Audio input failures return to settings and do
not mention video resolutions or pixel formats.

- [ ] **Step 6: Implement ordered shutdown and settings reopen**

For audio-only close/restart:

```text
SetEvent(audioOnlyStopEvent)
-> join audio-only capture thread
-> wasapiRenderer.Stop()
-> destroy mixer resources
-> CloseSavedLog()
```

Confirm `RunAudioOnlyCapture` detaches its callback and releases graph objects
before returning and before `CoUninitialize`. Reset the event only before a new
run. All early failures follow the same cleanup path.

- [ ] **Step 7: Add bounded non-real-time summaries**

The mixer/application timer writes no more than once every ten seconds when
`saveLog` is enabled. Each summary contains mode, endpoint names, packet/ring/
padding frames, app-estimated latency snapshot, underrun/overrun/late-packet,
drift ppm, and clipping count. Write one final summary after workers stop.
Never place Logger calls in callback, ring, resampler, or WASAPI packet code.

- [ ] **Step 8: Add composition and boundary tests**

Extend `ApplicationPolicyTests`, `ApplicationTests`, and
`AudioOnlyCaptureLinkTests` to verify audio-only maps to the mixer and no video
host; force-settings remains common; settings restart preserves AudioOnly; the
audio-only link target contains no D3D11/decoder/video callback sources or
graphics libraries; stop policy signals capture before stopping WASAPI; and
summary throttling emits at 0/10-second intervals, never per packet.

- [ ] **Step 9: Run Task 8 verification**

```powershell
cmake --build build-refactor --config Release --target ApplicationPolicyTests ApplicationTests SettingsRoundTripTests AudioOnlyCaptureLinkTests LowLatencyCaptureViewer
& $ctest --test-dir build-refactor -C Release -R "ApplicationPolicyTests|ApplicationTests|SettingsRoundTripTests|AudioOnlyCaptureLinkTests" --output-on-failure
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1 -SkipConfigure
& $ctest --test-dir build-refactor -C Release --output-on-failure
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer diff --check
```

Run both settings modes without capture hardware to verify safe return to
settings and that AudioOnly logs no D3D initialization.

- [ ] **Step 10: Commit and independently review Task 8**

```powershell
git add CMakeLists.txt src/app src/capture src/ui src/main.cpp tests
git commit -m "feat: compose selectable audio-only mode"
```

Reviewer focus: one-ring ownership, exact PCM probe parity, no video/D3D in
AudioOnly, original video path preservation, callback/COM/thread lifetime,
stop ordering, logging boundary, and absence of new real-time waits/copies.
Resolve every Critical/Important finding and re-review before Task 9.

---

### Task 9: Document, Audit, Prepare User Hardware Verification, and Final Review

**Files:**
- Create: `docs/audio-only-latency-results.md`
- Create: `docs/release-notes-v1.2.0.md`
- Modify: `README.md`
- Modify: `README.ko.md`
- Modify: `BUILD_INFO.txt`
- Modify: `DESIGN.txt`
- Modify: `docs/audio-phase1-remediation-audit.md`

**Interfaces:**
- Consumes: completed Tasks 1-8 and user-provided hardware logs when available.
- Produces: truthful user documentation, source audit, repeatable manual test
  procedure, pending result matrix, and final independent review.

- [ ] **Step 1: Update user documentation**

Document the single executable's mode choice, mixer controls, Tab diagnostics,
spectrum behavior while minimized, optional bounded logs, exact 48 kHz PCM
input contract, Line In setup, and disabling Windows `Listen to this device`.
Include this statement in both languages:

```text
Removing the video preview does not guarantee lower audio latency.
The displayed value is an app-internal estimate and excludes capture hardware,
ADC, DAC, speaker, and acoustic delay.
```

Document filenames, `%LOCALAPPDATA%\LowLatencyCaptureViewer\logs`, 2 MB parts,
five files, seven days, and approximately 10 MB total bound.

- [ ] **Step 2: Write the hardware procedure and pending matrix**

Create `docs/audio-only-latency-results.md` with setup fields, exact commands,
log collection location, reset-after-warmup instruction, ten-minute duration,
and these rows:

```text
GC515 USB audio | Video+Audio MJPEG | Shared    | PCM 10 ms
GC515 USB audio | AudioOnly         | Shared    | PCM 10 ms
GC515 USB audio | AudioOnly         | Exclusive | PCM 10 ms
GC515 3.5 mm -> Line In | AudioOnly | Shared    | PCM 10 ms
GC515 3.5 mm -> Line In | AudioOnly | Exclusive | PCM 10 ms
```

Columns include callback interval min/max/average, app-estimated latency
min/max/average/recent, underruns, overruns, late packets, clipping, CPU/GPU,
subjective result, and log filename. Every unmeasured cell says
`사용자 측정 대기`. Add instructions to retry underrunning rows at 15 ms and
20 ms. State that Codex will analyze logs only after the user supplies them.

- [ ] **Step 3: Perform and record the source hot-path audit**

Compare the pre-feature base with HEAD and record exact file:line call sites
and counts for ring owners and `Push`/`Pop`; waits, mutexes, allocations,
Logger, FFT, and formatting in callback/WASAPI packet bodies; PCM copies,
queues, and workers; video upload/`VideoProcessorBlt`/real `Present`; audio-only
dependencies; and callback detach/graph release/join/`CoUninitialize` order.
Distinguish source proof from user-pending hardware proof.

- [ ] **Step 4: Run a clean Release verification**

```powershell
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1 -BuildDirectory build-audio-only-final
& "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe" --test-dir build-audio-only-final -C Release --output-on-failure
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer diff --check
```

Record the exact test count and outcome in `BUILD_INFO.txt`. Do not claim a
hardware run.

- [ ] **Step 5: Verify bounded logging without hardware**

Run automated logger tests and software smoke paths with logging disabled and
enabled. Confirm disabled creates no session log; enabled rotates timestamped
parts; pruning affects only managed names; size/count/age bounds hold; raw PCM,
video frames, FFT arrays, and per-packet peaks are absent. Confirm repeated
events are summarized no more than every ten seconds.

- [ ] **Step 6: Request final cumulative review**

Review Tasks 1-9 against the design and minimum-latency constraints. Require a
Critical/Important/Minor list and explicit verdict for:

```text
callback and WASAPI real-time safety
one playback ring and no whole-packet extra copy
no diagnostic/log/FFT wait or allocation on real-time paths
audio-only graph has no video or D3D dependency
video mode hot path and behavior remain intact
COM/callback/thread lifetime and all failure cleanup
settings backward compatibility and exact PCM preflight
log retention cannot delete unrelated files
latency labeling and pending hardware claims are truthful
```

If findings exist, apply one scoped fix wave, rerun covering tests and the full
Release gate, then request one scoped re-review. Do not advance with unresolved
Critical/Important findings.

- [ ] **Step 7: Commit Task 9 documentation**

```powershell
git add README.md README.ko.md BUILD_INFO.txt DESIGN.txt docs
git commit -m "docs: document audio-only monitoring verification"
```

- [ ] **Step 8: Hand off user hardware verification**

Provide the executable path, five-row test order, reset/warmup steps,
ten-minute requirement, fallback buffers, log folder, and exact files to
return. This is a user checkpoint, not a Task 10. Until artifacts return, the
repository remains explicit that hardware latency is unverified.

## Plan self-review checklist

- Task count: exactly Tasks 7, 8, and 9; no Task 10.
- Spec coverage: mixer/help/diagnostics/peaks/spectrum, composition/settings,
  shared logs, documentation/audit/user measurement all have owners.
- Hot path: no new queue, packet copy, thread, callback wait/allocation/log/FFT,
  WASAPI allocation/log/FFT/wait, or input resampler is requested.
- API consistency: UI uses `RequestReset`; shared PCM predicate is reused;
  mixer uses existing `AudioMixControls`; spectrum uses existing lossy tap.
- Truthfulness: hardware cells remain `사용자 측정 대기` until user logs exist.
- Review cadence: each task is implemented, verified, independently reviewed,
  fixed, and re-reviewed before the next task starts.
