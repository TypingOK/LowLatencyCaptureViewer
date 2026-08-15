# Audio Phase 1 Review Remediation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Correct every Critical and Important finding from the first audio-only review so the mixer, latency diagnostics, bounded logging, spectrum analyzer, and audio-only graph are complete and safe before UI composition begins.

**Architecture:** Keep the existing single callback → `PcmRingBuffer` → optional `DriftResampler` → WASAPI path. Apply channel mixing in the existing WASAPI temporary buffer, publish diagnostics through fixed atomic state, perform FFT and logging only off the real-time threads, and share one owned PCM DirectShow branch between combined and audio-only capture graphs.

**Tech Stack:** C++20, Win32, DirectShow, WASAPI/IAudioClient3, fixed-size radix-2 FFT, CMake, CTest, MSVC x64 Release `/W4`.

## Global Constraints

- Start from commit `4210881`; the reviewed implementation under correction is `0df31b5`.
- Keep exactly one playback `PcmRingBuffer` owned by `ApplicationState`.
- Do not add a playback queue or a full-packet PCM copy.
- Do not add waits, file I/O, FFT, allocation, retry loops, or a new mutex to `AudioCaptureCallback::SampleCB`.
- Do not add file I/O, FFT, per-wake allocation, or a new mutex to the normal WASAPI render loop.
- Keep existing WASAPI buffer selection, event wake, PCM target, drift correction, underrun handling, and endpoint-switch behavior.
- Use the existing `temp` buffer for mixing; allocate it once per endpoint initialization, never once per render wake.
- Treat spectrum and logs as lossy diagnostics; diagnostics must yield before playback.
- Audio-only code must not reference video media types, video callbacks, decoders, D3D11, swapchains, or preview windows.
- Release all graph-owned COM objects before `CoUninitialize`.
- Use test-first development for every behavior change and run the focused test after every green step.

## File Responsibility Map

- `src/audio/AudioMixer.*`: atomic mixer controls and pure saturated stereo-frame transformation.
- `src/audio/AudioLatencyStats.*`: single-writer accumulator, atomic published snapshot, and asynchronous reset request.
- `src/audio/SpectrumAnalyzer.*`: callback-safe decimated sample tap and UI-thread fixed FFT.
- `src/audio/AudioRuntimeContext.h`: required lifetime-safe references passed to WASAPI.
- `src/audio/WasapiRenderer.cpp`: existing output buffer consumer; integrates mixer and latency observation without a new queue.
- `src/diagnostics/Logger.*`: exact session-file matching, startup pruning, pre-write rotation, and failure isolation.
- `src/capture/PcmAudioBranch.*`: owns the shared DirectShow PCM Sample Grabber branch.
- `src/capture/CaptureGraphRuntime.cpp`: combined graph consumer of `PcmAudioBranch`.
- `src/capture/AudioOnlyCaptureGraph.cpp`: audio-only graph consumer with explicit COM teardown order.
- `src/app/ApplicationState.h` and `src/app/Application.cpp`: lifetime owners and runtime-context construction.
- `tests/*`: deterministic contracts; tests must not depend on capture hardware.

---

### Task 1: Harden Persisted Defaults and Parsing

**Files:**
- Modify: `src/config/SettingsStore.cpp`
- Modify: `tests/SettingsRoundTrip.cpp`

**Interfaces:**
- Consumes: `AppSettings`, `RunMode`, `AudioChannelMode`, `LoadSettingsFrom`, `SaveSettingsTo`
- Produces: backward-compatible defaults and validated mixer integer parsing

- [ ] **Step 1: Add failing empty-file and malformed-value tests**

Create a second temporary path whose file is empty, load it, and assert these literals:

```cpp
const AppSettings legacy = LoadSettingsFrom(emptyPath);
REQUIRE(legacy.runMode == RunMode::VideoAndAudio);
REQUIRE(legacy.leftVolumePercent == 100);
REQUIRE(legacy.rightVolumePercent == 100);
REQUIRE(legacy.channelMode == AudioChannelMode::Stereo);
REQUIRE(!legacy.audioMuted);
REQUIRE(legacy.audioOnlyHelpVersionSeen == 0);
```

Write `LeftVolume=abc`, `RightVolume=` and `ChannelMode=Unknown`, then assert 100, 100 and Stereo. Write `LeftVolume=-25` and `RightVolume=900`, then assert clamped values 0 and 200. Keep the existing round-trip and removed-video-format migration assertions.

- [ ] **Step 2: Verify RED**

Run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1 -SkipConfigure
```

Expected: `SettingsRoundTripTests` fails because malformed numeric strings currently become zero.

- [ ] **Step 3: Implement strict integer parsing**

Add a local helper that accepts a complete decimal string only:

```cpp
int ReadBoundedInt(const wchar_t* value, int fallback, int minimum, int maximum) {
    if (!value || !*value) return fallback;
    wchar_t* end = nullptr;
    errno = 0;
    const long parsed = wcstol(value, &end, 10);
    if (errno == ERANGE || end == value || *end != L'\0') return fallback;
    return std::clamp(static_cast<int>(parsed), minimum, maximum);
}
```

Use it for left/right volume and help version. Preserve the existing accepted enum spellings exactly.

- [ ] **Step 4: Run focused green verification**

Run `build-refactor\Release\SettingsRoundTripTests.exe`. Expected: exit code 0.

- [ ] **Step 5: Commit**

```powershell
git add src/config/SettingsStore.cpp tests/SettingsRoundTrip.cpp
git commit -m "fix: validate audio-only settings defaults"
```

---

### Task 2: Integrate Mixer Controls Into the Existing WASAPI Buffer

**Files:**
- Modify: `src/audio/AudioMixer.h`
- Modify: `src/audio/AudioMixer.cpp`
- Modify: `src/audio/AudioRuntimeContext.h`
- Modify: `src/audio/WasapiRenderer.cpp`
- Modify: `src/app/ApplicationState.h`
- Modify: `src/app/Application.cpp`
- Modify: `tests/AudioMixerTests.cpp`

**Interfaces:**
- Consumes: existing output `temp`, master-volume ramp, `AppSettings` mixer fields
- Produces:

```cpp
struct AudioMixFrameResult { int16_t left; int16_t right; bool clipped; };
AudioMixFrameResult MixStereoFrame(int16_t left, int16_t right,
                                   const AudioMixSnapshot& controls,
                                   double masterGain) noexcept;
```

`AudioRuntimeContext` gains required `AudioMixControls& mixControls` and `std::atomic<uint64_t>& clippedFrames` references.

- [ ] **Step 1: Replace the mixer tests with a failing table-driven contract**

Use literal expected results for these inputs:

```text
Stereo:      (1000,-2000) → (1000,-2000)
Mono:        (1000,3000)  → (2000,2000)
LeftToBoth:  (1000,3000)  → (1000,1000)
RightToBoth: (1000,3000)  → (3000,3000)
Swap:        (1000,3000)  → (3000,1000)
Muted:       (1000,3000)  → (0,0)
L200/R50:    (1000,2000)  → (2000,1000)
Positive clip at 200%: 30000 → 32767, clipped=true
Negative clip at 200%: -30000 → -32768, clipped=true
```

Assert the default snapshot returns byte-identical values and `clipped=false`. Add a producer/reader atomic-controls loop that only accepts complete enum values and volumes within 0..200.

- [ ] **Step 2: Verify RED**

Build `AudioMixerTests`. Expected: compile failure because `AudioMixFrameResult` and the new signature do not exist.

- [ ] **Step 3: Implement the pure mixer and default fast-path predicate**

Add:

```cpp
bool RequiresChannelMix(const AudioMixSnapshot& snapshot) noexcept;
```

It returns false only for left=100, right=100, Stereo and unmuted. `MixStereoFrame` uses 32/64-bit intermediates, applies channel mapping before gains, clamps once, and reports clipping if either channel exceeded 16-bit range.

- [ ] **Step 4: Add lifetime owners and initialize controls**

Add one `AudioMixControls` and one `audioClippedFrames` atomic to `ApplicationState`. Before starting `WasapiRenderer`, call `Set` with `volumePercent`, left/right values, channel mode and mute. Pass both objects as required references in `AudioRuntimeContext`; remove nullable/default mixer state.

- [ ] **Step 5: Apply the snapshot in the existing render buffer**

In each writable WASAPI packet:

1. Load one `AudioMixSnapshot`.
2. Preserve the existing master-volume ramp calculation.
3. If the new channel controls are default, use the existing volume loop unchanged.
4. Otherwise transform `temp[frame*2]` and `temp[frame*2+1]` in place.
5. Count at most one clipped event per frame and perform one relaxed `fetch_add` after the loop.
6. Keep the existing single `memcpy` from `temp` to WASAPI output.

Do not modify `PcmRingBuffer`, `DriftResampler`, buffer sizing, or wake logic.

- [ ] **Step 6: Run focused and regression tests**

Run `AudioMixerTests`, `AudioBufferTests`, and the Release verifier. Inspect the diff around the render loop and confirm there is no second `Pop`, `Render`, `memcpy`, queue, allocation, wait, Logger call or FFT call.

- [ ] **Step 7: Commit**

```powershell
git add src/audio/AudioMixer.h src/audio/AudioMixer.cpp src/audio/AudioRuntimeContext.h src/audio/WasapiRenderer.cpp src/app/ApplicationState.h src/app/Application.cpp tests/AudioMixerTests.cpp
git commit -m "fix: integrate mixer into wasapi output path"
```

---

### Task 3: Make Latency Statistics Active and Race-Free

**Files:**
- Modify: `src/audio/AudioLatencyStats.h`
- Modify: `src/audio/AudioLatencyStats.cpp`
- Modify: `src/audio/AudioRuntimeContext.h`
- Modify: `src/audio/WasapiRenderer.cpp`
- Modify: `src/app/ApplicationState.h`
- Modify: `src/app/Application.cpp`
- Modify: `tests/AudioLatencyStatsTests.cpp`

**Interfaces:**
- Produces:

```cpp
void RequestReset(uint64_t nowMs, uint64_t warmupMs) noexcept;
void Observe(uint32_t ringFrames, uint32_t resamplerFrames,
             uint32_t wasapiPaddingFrames, uint64_t nowMs) noexcept;
AudioLatencySnapshot Snapshot() const noexcept;
```

- [ ] **Step 1: Write failing deterministic and concurrent tests**

Add separate assertions for warmup, current/min/max/all-time average, recent ten-second expiry, reset-on-next-observe, and reset after a synthetic endpoint generation change. Use literal frame counts where 480 frames = 10,000 µs. Add one writer thread performing 100,000 `Observe` calls and one reader repeatedly calling `Snapshot`; assert samples never decrease between resets and every non-negative minimum is `<= current <= maximum` for a successfully generation-stable snapshot.

- [ ] **Step 2: Verify RED**

Build `AudioLatencyStatsTests`. Expected: compile failure because `RequestReset` and zero-argument `Snapshot` do not exist.

- [ ] **Step 3: Implement single-writer state and atomic publication**

Keep ten `{second,sumUs,count}` buckets as render-thread-only plain data. Store reset epoch/warmup as atomic request fields. Publish snapshot fields as atomics plus an even/odd generation:

```text
generation += 1 (odd)
publish fields with relaxed stores
generation += 1 with release (even)
```

`Snapshot` reads generation with acquire before and after; on mismatch or odd generation, it returns the last locally complete read only when the second read matches. It never waits or loops indefinitely; at most two attempts are allowed before returning an unavailable snapshot.

- [ ] **Step 4: Connect the required runtime owner**

Add one `AudioLatencyStats` to `ApplicationState`. Change `AudioRuntimeContext::latencyStats` from nullable pointer to reference and pass it from `Application`. Delete the null guard in `WasapiRenderer`.

- [ ] **Step 5: Reset on every successful WASAPI start**

Immediately after `IAudioClient::Start` succeeds, call `RequestReset(GetTickCount64(), 2000)`. This covers initial start and every endpoint reopen. Continue calling `Observe` once after successful padding retrieval. Do not format or log the snapshot in the render thread.

- [ ] **Step 6: Verify**

Run `AudioLatencyStatsTests`, `AudioBufferTests`, and Release build. Repeat the concurrent test under Debug once to increase race exposure; it must terminate without hangs.

- [ ] **Step 7: Commit**

```powershell
git add src/audio/AudioLatencyStats.h src/audio/AudioLatencyStats.cpp src/audio/AudioRuntimeContext.h src/audio/WasapiRenderer.cpp src/app/ApplicationState.h src/app/Application.cpp tests/AudioLatencyStatsTests.cpp
git commit -m "fix: publish race-free audio latency statistics"
```

---

### Task 4: Complete Bounded and Safe Log Rotation

**Files:**
- Modify: `src/diagnostics/Logger.h`
- Modify: `src/diagnostics/Logger.cpp`
- Modify: `tests/LoggerTests.cpp`

**Interfaces:**
- Produces `LoggerLimits` with `maxPartBytes`, `maxFiles`, `maxTotalBytes`, and `maxAge`.
- Produces an exact pure matcher:

```cpp
bool IsManagedLogFileName(std::wstring_view name) noexcept;
```

- [ ] **Step 1: Write failing matcher and startup-pruning tests**

Assert true for the two valid forms and false for `LowLatencyCapture_notes.log`, missing digits, wrong extension, `_part.log`, `smoke-test.log`, and a directory with a matching name. In an isolated temporary log directory, create controlled files with explicit last-write times and sizes. Open the logger and assert files older than the injected age, beyond count, and beyond total size are removed oldest-first before the new session is opened.

- [ ] **Step 2: Write failing pre-write rotation and failure-isolation tests**

With `maxPartBytes=64`, write two known UTF-8 lines and assert no managed part exceeds 64 bytes and the second line is wholly in `_part02.log`. Set `maxFiles=2` and `maxTotalBytes=128`, create three sessions, and assert both limits. Preserve `LowLatencyCapture_notes.log` and `smoke-test.log`. Make the log directory unwritable or replace it with a regular file; assert `Print(stderr, ...)` still succeeds and no capture-facing exception escapes.

- [ ] **Step 3: Verify RED**

Build and run `LoggerTests`. Expected: failures for startup pruning, total bytes, exact matching and pre-write rotation.

- [ ] **Step 4: Implement exact matching and stable pruning**

Parse fixed character positions instead of prefix matching. Enumerate only regular non-symlink files, remove expired files, then stable-sort by last-write time and filename. Remove oldest entries until adding the new session leaves room under count and total limits.

- [ ] **Step 5: Rotate before writing**

Format the saved-log representation before acquiring/while holding the logger mutex using a bounded stack-first buffer and a heap fallback only on this non-real-time caller. If the encoded message itself exceeds `maxPartBytes`, skip only saved-file output. Otherwise rotate before the write that would exceed the current part. On open/write/rotation failure, close and disable `savedLogFile_` while continuing stderr output.

- [ ] **Step 6: Verify**

Run `LoggerTests` twice to exercise cleanup across sessions, then Release verifier and `git diff --check`.

- [ ] **Step 7: Commit**

```powershell
git add src/diagnostics/Logger.h src/diagnostics/Logger.cpp tests/LoggerTests.cpp
git commit -m "fix: bound and isolate diagnostic log retention"
```

---

### Task 5: Replace Direct Frequency Scans With a Fixed FFT

**Files:**
- Modify: `src/audio/SpectrumAnalyzer.h`
- Modify: `src/audio/SpectrumAnalyzer.cpp`
- Modify: `tests/SpectrumAnalyzerTests.cpp`

**Interfaces:**
- Keeps `SpectrumSampleTap::ObserveStereo`, `TakeLatest`, and `CalculateSpectrumBars` public names.
- Adds `kSpectrumFftSize = 1024` and persistent atomic decimation phase.

- [ ] **Step 1: Write failing tap tests**

Assert disabled collection returns zero; two callbacks with 3 and 5 frames produce exactly two decimated samples across the boundary; overflowing capacity returns the newest bounded window; input PCM bytes remain unchanged; and a forced producer overwrite during consumption causes `TakeLatest` to return zero rather than retry.

- [ ] **Step 2: Write failing spectral tests**

Generate literal-amplitude sine fixtures at the effective 12 kHz visualization rate for 100 Hz, 1 kHz and 5 kHz. Assert their maximum bar indices strictly increase, the target bar is measurably above silence, all values lie in 0.0..1.0, and zero input yields zero bars. Do not derive expected indices with production mapping functions.

- [ ] **Step 3: Verify RED**

Run `SpectrumAnalyzerTests`. Expected: callback-boundary decimation and overwrite detection fail; current implementation also lacks the FFT structure required by the source audit.

- [ ] **Step 4: Implement the tap consistency protocol**

Persist phase across callbacks. Store each slot before release-publishing sequence. `TakeLatest` captures sequence, copies at most the caller span, captures sequence again, and returns zero if the producer advanced far enough to overlap the copied range. Do not spin, block, allocate, or lock.

- [ ] **Step 5: Implement the 1024-point radix-2 FFT**

Use fixed `std::array<float,1024>` Hann coefficients and `std::array<std::complex<float>,1024>` working data. Zero-pad short input, perform in-place bit reversal and iterative butterfly stages, calculate magnitudes, aggregate bins between 40 Hz and 6 kHz into 24 logarithmic bands, and normalize to 0.0..1.0. No FFT work is called from `ObserveStereo`.

- [ ] **Step 6: Verify callback risk and tests**

Run `SpectrumAnalyzerTests`, `AudioBufferTests`, and Release build. Search `AudioCaptureCallback.cpp` and `ObserveStereo` for `new`, `vector`, `mutex`, `Wait`, Logger and FFT symbols; expected: none. Confirm `CalculateSpectrumBars` has no caller in callback or WASAPI files.

- [ ] **Step 7: Commit**

```powershell
git add src/audio/SpectrumAnalyzer.h src/audio/SpectrumAnalyzer.cpp tests/SpectrumAnalyzerTests.cpp
git commit -m "fix: use fixed fft for audio spectrum diagnostics"
```

---

### Task 6: Share the PCM Branch and Correct COM Lifetime

**Files:**
- Create: `src/capture/PcmAudioBranch.h`
- Create: `src/capture/PcmAudioBranch.cpp`
- Create: `tests/PcmAudioBranchTests.cpp`
- Modify: `src/capture/CaptureGraph.h`
- Modify: `src/capture/CaptureGraph.cpp`
- Modify: `src/capture/CaptureGraphRuntime.cpp`
- Modify: `src/capture/AudioOnlyCaptureGraph.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces `PcmAudioBranchConfig` and owned `PcmAudioBranch` exactly as defined in the remediation design.
- Both graph runtimes consume the same `Connect`, `DetachCallback`, and `Reset` implementation.

- [ ] **Step 1: Write failing ownership-order tests**

Use small fake COM objects implementing only the interfaces exercised by the branch, with an operation recorder. Assert successful reset order begins with callback detachment and releases pins/filters/callback afterward. Assert partial failure at every connection stage can call `Reset` twice without a double release. Assert the destructor delegates to `Reset`.

- [ ] **Step 2: Verify RED**

Configure/build `PcmAudioBranchTests`. Expected: missing header and symbols.

- [ ] **Step 3: Implement the owned shared branch**

Move the PCM `AM_MEDIA_TYPE`, Sample Grabber creation, 48 kHz stereo request, callback creation, Null Renderer creation, pin connection and allocator reporting from `CaptureGraphRuntime.cpp` into `PcmAudioBranch`. Check every HRESULT. `DetachCallback` must be idempotent; `Reset` must call it first and release references in reverse acquisition order.

- [ ] **Step 4: Replace both duplicated call sites**

In combined mode, preserve the existing audio-source selection and call `PcmAudioBranch::Connect` after obtaining `audioPin`. In audio-only mode, preserve internal/separate audio-source selection and call the same method. Remove duplicated Sample Grabber, media type and Null Renderer code from both runtimes.

- [ ] **Step 5: Fix apartment teardown order**

On every `RunAudioOnlyCapture` exit path:

```text
stop graph if it ran
PcmAudioBranch::Reset
CaptureGraph::Reset
release source filter and source pin owners
CoUninitialize
```

Use an RAII COM-apartment guard declared before graph-owned objects or an explicit single cleanup block. No COM `Release` may occur after `CoUninitialize`.

- [ ] **Step 6: Add a video-free link target**

Add `AudioOnlyCaptureLinkTests` containing the audio-only graph, `CaptureGraph`, `PcmAudioBranch`, audio callback, ring and required DirectShow/device helpers. Do not include `VideoCaptureCallback.cpp`, `LatestVideoFrame.cpp`, `CompressedDecoder.cpp`, `D3D11Renderer.cpp`, D3D11 libraries, DXGI, Media Foundation decoder libraries, or a preview HWND dependency. The test executable only verifies the policy and link boundary; it must not enumerate hardware automatically.

- [ ] **Step 7: Verify**

Run `PcmAudioBranchTests`, `CaptureModePolicyTests`, `AudioOnlyCaptureLinkTests`, all existing capture tests and Release verifier. Search the audio-only target and source for `MEDIATYPE_Video`, `D3D11`, `DXGI`, `CompressedDecoder`, `VideoCaptureCallback`, `LatestVideoFrame`, `Present`, and `HWND`; expected: no matches in production audio-only graph dependencies.

- [ ] **Step 8: Commit**

```powershell
git add CMakeLists.txt src/capture/PcmAudioBranch.h src/capture/PcmAudioBranch.cpp src/capture/CaptureGraph.h src/capture/CaptureGraph.cpp src/capture/CaptureGraphRuntime.cpp src/capture/AudioOnlyCaptureGraph.cpp tests/PcmAudioBranchTests.cpp
git commit -m "fix: share and isolate directshow pcm audio branch"
```

---

### Task 7: Full Real-Time Audit and Independent Re-Review

**Files:**
- Create: `docs/audio-phase1-remediation-audit.md`
- Verify: all files changed since `0df31b5`

**Interfaces:**
- Consumes: completed Tasks 1~6
- Produces: reproducible build/test evidence and independent review verdict

- [ ] **Step 1: Run a fresh clean Release configure and test**

Use a new directory so stale objects cannot hide missing dependencies:

```powershell
powershell -ExecutionPolicy Bypass -File tools\verify-refactor.ps1 -BuildDirectory build-audio-remediation
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath
$ctest = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe'
& $ctest --test-dir build-audio-remediation -C Release --output-on-failure
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer diff --check 0df31b5..HEAD
```

Expected: Release application and every test target build; CTest reports zero failures; diff check exits 0.

- [ ] **Step 2: Record the hot-path audit**

Use `rg` and `git diff 0df31b5..HEAD` to record exact owners/call sites for:

```text
PcmRingBuffer declarations and construction
PcmRingBuffer::Push and Pop
DriftResampler::Render
memcpy involving PCM
WaitFor* calls
Logger calls
CalculateSpectrumBars calls
new/vector/mutex in callback and render bodies
video Upload, VideoProcessorBlt and Present
```

The document must state observed counts and file:line locations, not only “unchanged”. Required result: one playback ring; one existing output copy; no diagnostic wait/log/FFT/allocation/mutex on the real-time bodies; no additional video upload/blit/present.

- [ ] **Step 3: Audit runtime integration and lifetime**

Confirm `AudioMixControls`, clipped counter and `AudioLatencyStats` each have one application owner and are passed as non-null references. Confirm all worker threads are joined before those owners are destroyed. Confirm both graph modes use `PcmAudioBranch`, callback detachment precedes releases, and all graph releases precede `CoUninitialize`.

- [ ] **Step 4: Request independent subagent review**

Review range: `0df31b5..HEAD`. Require Critical/Important/Minor findings and an explicit ready verdict. Reviewer focus:

```text
no new callback/render wait, allocation, file I/O, FFT or mutex
one playback ring and no extra full-packet copy
unchanged WASAPI latency/buffer/wake semantics
spectrum/log failure isolation
audio-only graph free of video/D3D dependencies
COM/callback/event/thread lifetime
race-free latency publication and reset
exact safe logger retention
tests proving integrations rather than dead code
```

- [ ] **Step 5: Resolve findings and request final re-review**

For every Critical or Important finding, first add a failing regression test, then implement the fix, run focused tests and the full Release verifier. Request a second read-only review over the updated range. Do not proceed to original Task 7 UI work until the final reviewer reports zero Critical and zero Important findings.

- [ ] **Step 6: Commit the audit after the final review**

```powershell
git add docs/audio-phase1-remediation-audit.md
git commit -m "docs: audit audio phase one real-time safety"
```

## Plan Self-Review Result

- Spec coverage: mixer runtime integration and clipping are Task 2; race-free active latency stats are Task 3; exact bounded logs are Task 4; fixed FFT and lossy tap are Task 5; shared branch and COM order are Task 6; full hot-path evidence and re-review are Task 7.
- Scope: this plan fixes only review findings in Tasks 1~6. Mixer UI, help, application mode dispatch, periodic UI-thread logs and hardware measurements remain in the original Tasks 7~9 after this gate passes.
- Placeholder scan: no deferred markers or unspecified “add tests” steps remain. Each behavior lists concrete inputs, expected results or an exact source-audit condition.
- Type consistency: `AudioMixFrameResult`, required `AudioRuntimeContext` references, `AudioLatencyStats` methods, `LoggerLimits`, `IsManagedLogFileName`, `PcmAudioBranchConfig`, and `PcmAudioBranch` are defined before their consumers.
- Latency check: the plan adds no queue or PCM packet copy. New steady-state work is one mixer snapshot and optional in-place integer processing plus fixed latency arithmetic; all FFT and logging stay outside real-time threads.
