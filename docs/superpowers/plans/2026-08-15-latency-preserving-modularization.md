# Latency-Preserving Modularization Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Split `src/main.cpp` into focused modules without changing observable behavior or adding latency to the capture-to-Present and capture-to-WASAPI paths.

**Architecture:** Preserve the existing DirectShow graph, latest-sample-only video exchange, D3D11 upload ring, Video Processor, and WASAPI render loop while moving them behind concrete, narrow interfaces. Extract leaf modules first, compile after every extraction, and move orchestration last so no step becomes a simultaneous rewrite.

**Tech Stack:** C++20, Win32, DirectShow, Media Foundation, D3D11/DXGI/D2D/DirectWrite, WASAPI, CMake 3.24+, MSVC x64, Inno Setup 6.

## Global Constraints

- The latest video sample slot remains capacity one; never introduce an application video frame queue.
- The DirectShow video and audio callbacks must copy or exchange data and return immediately; no rendering, decoding, UI, or file I/O in callbacks.
- Preserve the raw NV12/YUY2 path and the existing three-texture D3D11 upload ring.
- Do not add per-frame heap allocation, an extra full-frame copy, a worker-message hop, or a virtual dispatch layer to the normal raw-video path.
- With drift correction Off, PCM must bypass the resampler completely.
- Runtime statistics remain atomic/non-blocking on the hot path; optional logging must not run per frame.
- Do not add third-party runtime dependencies or change the static MSVC runtime configuration.
- Every extraction must preserve settings keys, defaults, Korean/English text, shortcuts, window behavior, and error recovery.
- A task is not complete until Release x64 builds with `/W4` and `git diff --check` succeeds.
- Hardware latency comparison must use the same capture device, mode, monitor, presentation setting, and audio setting before and after refactoring.

---

## Target File Map

| File | Responsibility |
| --- | --- |
| `src/app/AppTypes.h` | Shared enums and small value types |
| `src/app/AppContext.h` | Explicit references to process-wide state used by orchestrators |
| `src/app/Application.h/.cpp` | Startup, settings/viewer transition, subsystem lifetime |
| `src/capture/DirectShowTypes.h` | Local Sample Grabber COM declarations and media GUIDs |
| `src/capture/DeviceEnumerator.h/.cpp` | DirectShow video/audio device discovery |
| `src/capture/DirectShowHelpers.h/.cpp` | Filter, pin, moniker, and media-type utilities |
| `src/capture/CaptureGraph.h/.cpp` | Build, run, stop, and destroy the single DirectShow graph |
| `src/capture/VideoCaptureCallback.h/.cpp` | Latest-video-sample callback |
| `src/capture/AudioCaptureCallback.h/.cpp` | PCM callback into fixed ring buffer |
| `src/video/VideoFormats.h/.cpp` | Mode probing, ranking, and pin configuration |
| `src/video/LatestVideoFrame.h/.cpp` | Capacity-one sample exchange and frame event |
| `src/video/CompressedDecoder.h/.cpp` | Media Foundation compressed-to-NV12 transform |
| `src/video/D3D11Renderer.h/.cpp` | GPU resources, upload, processing, overlays, Present, recovery |
| `src/audio/PcmRingBuffer.h/.cpp` | Fixed-capacity stereo PCM ring |
| `src/audio/DriftResampler.h/.cpp` | Optional bounded sinc resampling |
| `src/audio/AudioEndpointEnumerator.h/.cpp` | WASAPI endpoints and IAudioClient3 capability probing |
| `src/audio/DefaultEndpointWatcher.h/.cpp` | Default render endpoint change notification |
| `src/audio/WasapiRenderer.h/.cpp` | Shared/Exclusive render thread and volume ramp |
| `src/config/AppSettings.h` | Persisted settings model and defaults |
| `src/config/AppPaths.h/.cpp` | Executable and LocalAppData paths |
| `src/config/SettingsStore.h/.cpp` | INI load/save/migration |
| `src/diagnostics/RuntimeStats.h/.cpp` | Atomic video/audio counters and snapshots |
| `src/diagnostics/Logger.h/.cpp` | stderr and optional saved log |
| `src/diagnostics/OsdTextBuilder.h/.cpp` | Runtime OSD string construction |
| `src/ui/UiStrings.h` | Korean/English strings and selected language |
| `src/ui/WindowSizing.h/.cpp` | DPI, aspect ratio, placement, and edge snap calculations |
| `src/ui/SettingsWindow.h/.cpp` | Settings controls, preflight, validation, result |
| `src/ui/ViewerWindow.h/.cpp` | Viewer HWND, input, fullscreen, OSD toggle |
| `src/main.cpp` | `wWinMain` constructing and running `Application` only |

---

### Task 1: Establish Reproducible Baseline and Build Gate

**Files:**
- Create: `docs/refactor-baseline-v1.0.6.2.md`
- Create: `tools/verify-refactor.ps1`
- Modify: `.gitignore`

**Interfaces:**
- Consumes: Existing CMake project and Tab OSD values.
- Produces: `tools/verify-refactor.ps1 -BuildDirectory <path>` returning nonzero on configure/build/static-check failure; a human-filled baseline record for the tested device.

- [ ] **Step 1: Record the clean source state**

Run:

```powershell
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer status --short
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer rev-parse HEAD
cmake --version
```

Expected: clean status before task edits, commit `bdd8c3e` or its descendant, and CMake 3.24 or newer.

- [ ] **Step 2: Create the baseline document with exact fields**

Create `docs/refactor-baseline-v1.0.6.2.md` containing:

```markdown
# Refactor Baseline v1.0.6.2

- Commit:
- Capture device:
- Audio capture source:
- Output device and Shared/Exclusive mode:
- Resolution / pixel format / requested FPS / negotiated FPS:
- Presentation mode and monitor refresh rate:
- Drift correction and PCM target:

| Run | Duration | Captured | Presented | Replaced | App latency latest/observed range | Audio underrun | Audio overrun |
| --- | ---: | ---: | ---: | ---: | --- | ---: | ---: |
| 1 | 10 s | | | | | | |
| 2 | 10 s | | | | | | |
| 3 | 10 s | | | | | | |

Notes: Record values from the Tab OSD after its two-second warm-up. Do not change settings between runs.
```

- [ ] **Step 3: Add a single verification command**

Implement `tools/verify-refactor.ps1` with parameters `BuildDirectory` defaulting to `build-refactor` and `SkipConfigure`. It must run:

```powershell
cmake -S . -B $BuildDirectory -A x64
cmake --build $BuildDirectory --config Release
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer diff --check
```

Use `$LASTEXITCODE` after each external command and `exit $LASTEXITCODE` immediately on failure. Do not delete or clean an existing build directory.

- [ ] **Step 4: Ignore only the new build output**

Add `/build-refactor/` to `.gitignore`; do not broaden existing ignore patterns.

- [ ] **Step 5: Verify baseline build**

Run:

```powershell
powershell -ExecutionPolicy Bypass -File tools/verify-refactor.ps1
```

Expected: Release executable produced at `build-refactor/Release/LowLatencyCaptureViewer.exe`, no `/W4` compile errors, exit code 0.

- [ ] **Step 6: Capture hardware baseline**

Run the Release executable three times for at least 10 seconds using the same GC573 mode, fill every baseline table cell, and note any existing instability. If hardware is unavailable, explicitly write `Hardware baseline pending: <reason>` and do not invent values; Task 12 cannot be declared latency-verified until this is completed.

- [ ] **Step 7: Commit**

```powershell
git add .gitignore tools/verify-refactor.ps1 docs/refactor-baseline-v1.0.6.2.md
git commit -m "test: establish modularization baseline"
```

---

### Task 2: Extract Shared Types, Settings Model, Paths, and Logging

**Files:**
- Create: `src/app/AppTypes.h`
- Create: `src/config/AppSettings.h`
- Create: `src/config/AppPaths.h`
- Create: `src/config/AppPaths.cpp`
- Create: `src/config/SettingsStore.h`
- Create: `src/config/SettingsStore.cpp`
- Create: `src/diagnostics/Logger.h`
- Create: `src/diagnostics/Logger.cpp`
- Modify: `src/main.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: `AppSettings LoadSettings()`, `void SaveSettings(const AppSettings&)`, `void MigrateLegacySettings()`, path functions returning `std::wstring`, and a `Logger` with `Open`, `Close`, `Print`, and `LogHr`.
- Consumes: Win32 profile APIs and the exact existing INI keys/defaults.

- [ ] **Step 1: Add a settings round-trip test mode to the verifier**

Add `tests/SettingsRoundTrip.cpp` as a small C++ executable that writes an `AppSettings` containing non-default values to a temporary INI path, reloads it, and asserts equality for every persisted field. Make `SettingsStore` accept an explicit path overload:

```cpp
AppSettings LoadSettingsFrom(const std::wstring& path);
bool SaveSettingsTo(const AppSettings& settings, const std::wstring& path);
```

Add a CMake target `SettingsRoundTripTests` and `add_test(NAME SettingsRoundTripTests COMMAND SettingsRoundTripTests)` under `include(CTest)`.

- [ ] **Step 2: Run the test before extraction**

Run:

```powershell
cmake -S . -B build-refactor -A x64
cmake --build build-refactor --config Release --target SettingsRoundTripTests
```

Expected: build fails because `AppSettings` and `SettingsStore` headers do not exist yet.

- [ ] **Step 3: Move types without renaming persisted concepts**

Move `AudioMode`, `DriftCorrectionMode`, `VolumeHudPosition`, `VideoPreset`, `PresentationMode`, `ScalingMode`, `VideoPixelFormat`, `UiLanguage`, `InternalCaptureAudioState`, `CaptureDeviceInfo`, `AudioEndpointInfo`, `PixelFormatSupport`, `InternalCaptureAudioProbe`, and `VideoPresetInfo` to `AppTypes.h`. Move `AppSettings` and its exact defaults to `AppSettings.h`.

- [ ] **Step 4: Extract paths and settings persistence**

Move `AppDirectory`, `UserDataDirectory`, `LogDirectory`, `EnsureUserDataDirectory`, `SettingsPath`, `MigrateLegacySettings`, `LoadSettings`, and `SaveSettings`. Pass or return `AppSettings`; do not access `g_settings` inside `SettingsStore.cpp`.

- [ ] **Step 5: Extract logging**

Move `TeeFwprintf`, `HrText`, `LogHr`, `OpenSavedLog`, and `CloseSavedLog` into `Logger`. Preserve the mutex and optional file behavior. Do not call the logger from video or audio callbacks.

- [ ] **Step 6: Register sources and run tests**

Add the new `.cpp` files to `LowLatencyCaptureViewer` and the settings sources to the test target. Run:

```powershell
ctest --test-dir build-refactor -C Release --output-on-failure
powershell -ExecutionPolicy Bypass -File tools/verify-refactor.ps1 -SkipConfigure
```

Expected: round-trip PASS, application Release build PASS.

- [ ] **Step 7: Commit**

```powershell
git add CMakeLists.txt src/app src/config src/diagnostics/Logger.* src/main.cpp tests/SettingsRoundTrip.cpp
git commit -m "refactor: extract settings paths and logging"
```

---

### Task 3: Extract DirectShow Declarations, Helpers, and Device Enumeration

**Files:**
- Create: `src/capture/DirectShowTypes.h`
- Create: `src/capture/DirectShowHelpers.h/.cpp`
- Create: `src/capture/DeviceEnumerator.h/.cpp`
- Modify: `src/main.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: `EnumerateCaptureDevices()`, `EnumerateCaptureAudioDevices()`, `FindCaptureFilter(...)`, `FindCaptureAudioFilter(...)`, pin lookup functions, and RAII-safe media-type cleanup.
- Consumes: `CaptureDeviceInfo` from `AppTypes.h`, DirectShow COM interfaces, `Logger` only on non-hot diagnostic paths.

- [ ] **Step 1: Extract SDK compatibility declarations**

Move local `ISampleGrabberCB`, `ISampleGrabber`, CLSIDs, and local AVC1 GUID declarations verbatim to `DirectShowTypes.h`. Keep UUIDs and method order unchanged because they define COM ABI.

- [ ] **Step 2: Extract media and pin helpers**

Move `FreeMediaType`, `DeleteMediaType`, `FindOutputPinByName`, `GetFirstPin`, `FindOutputPinByMajorType`, `LogFilterPins`, `SuggestCaptureBuffer`, and `ReportConnectedAudioAllocator`. Keep ownership rules explicit in header comments: successful `IPin**`/`IBaseFilter**` results return one COM reference owned by the caller.

- [ ] **Step 3: Extract enumeration and matching**

Move moniker name functions, `EnumerateInputDevices`, both public enumerators, `FindCaptureFilter`, `NormalizedDeviceName`, `RelatedCaptureAudioScore`, and `FindCaptureAudioFilter`. Preserve exact matching scores and fallback order.

- [ ] **Step 4: Remove duplicate definitions and register sources**

Include the new headers from `main.cpp`; remove only the successfully extracted definitions. Add both `.cpp` files to CMake.

- [ ] **Step 5: Verify**

Run the full verifier. Then open the settings dialog and confirm the video and capture-audio lists contain the same entries and automatic related-audio selection is unchanged.

- [ ] **Step 6: Commit**

```powershell
git add CMakeLists.txt src/capture src/main.cpp
git commit -m "refactor: extract DirectShow discovery helpers"
```

---

### Task 4: Extract PCM Ring Buffer and Drift Resampler with Unit Tests

**Files:**
- Create: `src/audio/PcmRingBuffer.h/.cpp`
- Create: `src/audio/DriftResampler.h/.cpp`
- Create: `tests/AudioBufferTests.cpp`
- Modify: `src/main.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: `PcmRingBuffer::Push`, `Pop`, `AvailableFrames`, `Clear`; `DriftResampler::Render(PcmRingBuffer&, int16_t*, size_t, double)` and `Reset`.
- Consumes: Fixed 48 kHz, stereo, signed 16-bit PCM constants passed or declared once in the audio module.

- [ ] **Step 1: Write failing ring tests**

Test exact FIFO order, stereo channel preservation, partial pop, clear, and overflow dropping the oldest frames. For a capacity-four test ring, pushing frames `1..6` must pop `3,4,5,6` and report two dropped frames through a supplied counter/reference, not a global.

- [ ] **Step 2: Write failing resampler tests**

Feed a deterministic stereo ramp, render at ratios `1.0`, `0.999`, and `1.001`, assert produced frames never exceed request, samples remain within `int16_t`, ratio is clamped to the existing range, and `Reset()` clears buffered history.

- [ ] **Step 3: Confirm tests fail before extraction**

Build `AudioBufferTests`; expected failure is missing headers/classes.

- [ ] **Step 4: Extract implementations without algorithm changes**

Move `PcmRing` as `PcmRingBuffer` and `SincDriftResampler` as `DriftResampler`. Replace direct global-stat writes with lightweight references supplied in constructors or return counts to the caller. Keep the mutex scope and oldest-data-drop behavior identical.

- [ ] **Step 5: Make bypass explicit at the caller**

Retain this branch shape in the WASAPI path:

```cpp
if (settings.driftCorrection == DriftCorrectionMode::Off) {
    produced = pcmRing.Pop(output, requestedFrames);
} else {
    produced = driftResampler.Render(pcmRing, output, requestedFrames, ratio);
}
```

- [ ] **Step 6: Verify and commit**

Run `ctest` and the full verifier. Commit:

```powershell
git add CMakeLists.txt src/audio/PcmRingBuffer.* src/audio/DriftResampler.* src/main.cpp tests/AudioBufferTests.cpp
git commit -m "refactor: extract PCM buffering and drift correction"
```

---

### Task 5: Extract Audio Endpoints, Notifications, Callback, and WASAPI Renderer

**Files:**
- Create: `src/audio/AudioEndpointEnumerator.h/.cpp`
- Create: `src/audio/DefaultEndpointWatcher.h/.cpp`
- Create: `src/capture/AudioCaptureCallback.h/.cpp`
- Create: `src/audio/WasapiRenderer.h/.cpp`
- Modify: `src/main.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: endpoint enumeration/capability APIs; `AudioCaptureCallback(PcmRingBuffer&, RuntimeStats&)`; `WasapiRenderer::Start`, `Stop`, `SetVolume`, `SetBackgroundMuted`, and `ActiveEndpointName`.
- Consumes: `AppSettings`, `PcmRingBuffer`, `DriftResampler`, `RuntimeStats`, and DirectShow Sample Grabber ABI.

- [ ] **Step 1: Extract endpoint read-only functions**

Move `AudioEndpointFriendlyName`, `EnumerateAudioEndpoints`, `ConfiguredAudioEndpointName`, `ClosestSupportedSharedPeriod`, `GetConfiguredAudioEndpoint`, and `AudioClient3Support`. Preserve default-device following and explicit endpoint-ID behavior.

- [ ] **Step 2: Extract default endpoint notification**

Move `DefaultAudioEndpointNotification` to `DefaultEndpointWatcher`. Its callback increments an atomic generation only; it must not restart WASAPI inside the Windows notification callback.

- [ ] **Step 3: Extract audio capture callback**

Move `SampleGrabberCB` to `AudioCaptureCallback`. Inject `PcmRingBuffer&` and `RuntimeStats&`; preserve packet validation, timestamp collection, and immediate `Push` return path.

- [ ] **Step 4: Extract WASAPI renderer as one owned thread**

Move `TargetAudioVolumeGain`, `AudioRenderThreadWasapi`, and `AudioRenderThread`. `Start` copies immutable audio settings needed by the thread; `Stop` sets the running atomic, signals any wait event, joins the thread, then releases COM resources on their owning thread.

- [ ] **Step 5: Verify audio behavior**

Build, then smoke-test Shared, Exclusive, explicit endpoint, default endpoint following, volume 0/100/200 when enabled, background mute, drift Off/On, and endpoint change. Confirm drift Off does not increment resampled-output counters.

- [ ] **Step 6: Commit**

```powershell
git add CMakeLists.txt src/audio src/capture/AudioCaptureCallback.* src/main.cpp
git commit -m "refactor: isolate capture audio and WASAPI rendering"
```

---

### Task 6: Extract Video Formats and Capacity-One Latest Frame

**Files:**
- Create: `src/video/VideoFormats.h/.cpp`
- Create: `src/video/LatestVideoFrame.h/.cpp`
- Create: `src/capture/VideoCaptureCallback.h/.cpp`
- Create: `tests/LatestVideoFrameTests.cpp`
- Modify: `src/main.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: mode probing/configuration APIs; `LatestVideoFrame::Replace`, `Take`, `Clear`; `VideoCaptureCallback(LatestVideoFrame&, RuntimeStats&)`.
- Consumes: `VideoPixelFormat`, DirectShow media types, one Win32 event owned by `LatestVideoFrame`.

- [ ] **Step 1: Test capacity-one semantics**

Using a minimal fake/ref-counted `IMediaSample`, assert that replacing A with B before `Take()` returns only B, releases A, increments replaced count once, and `Clear()` releases the retained sample. Assert `Take()` leaves the slot empty.

- [ ] **Step 2: Extract format logic**

Move `IsCompressedVideoFormat`, subtype conversion/name helpers, `VideoFormatDetails`, `ConfigureVideoPin`, `GetActiveVideoPinFormat`, `ProbePixelFormats`, and raw-mode checks. Preserve Auto ranking: NV12, then YUY2; compressed modes remain opt-in/conditional.

- [ ] **Step 3: Extract latest frame and callback**

Move `LatestNv12Sample` as `LatestVideoFrame` and `VideoSampleGrabberCB` as `VideoCaptureCallback`. Preserve `IMediaSample::AddRef/Release`, mutex duration, event signaling, and timestamp capture. Do not copy raw frame bytes in the callback.

- [ ] **Step 4: Verify and commit**

Run unit tests and full verifier. Open settings for at least two resolutions and confirm identical format/FPS lists. Commit:

```powershell
git add CMakeLists.txt src/video/VideoFormats.* src/video/LatestVideoFrame.* src/capture/VideoCaptureCallback.* src/main.cpp tests/LatestVideoFrameTests.cpp
git commit -m "refactor: isolate latest-only video capture"
```

---

### Task 7: Extract Media Foundation Compressed Decoder

**Files:**
- Create: `src/video/CompressedDecoder.h/.cpp`
- Modify: `src/main.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: `CompressedDecoder::Initialize(const AM_MEDIA_TYPE&, int, int)`, `Decode(IMediaSample*, IMFMediaBuffer**)`, `Reset`, `Stride`.
- Consumes: Selected compressed DirectShow media type; produces contiguous NV12 buffers for the existing renderer.

- [ ] **Step 1: Move the class without redesigning transform flow**

Move `MediaFoundationCompressedDecoder`, local attribute-copy helpers, sequence-header handling, output-type negotiation, and `ProcessOutput` loop verbatim first. Rename only the class and public methods.

- [ ] **Step 2: Make ownership explicit**

Document that successful `Decode` returns one reference in `IMFMediaBuffer**`; caller releases it after upload. `Reset` sends transform shutdown messages and releases all MFT/media types.

- [ ] **Step 3: Verify raw path remains independent**

Inspect the call site and assert decoder construction/initialization occurs only when `IsCompressedVideoFormat(configuredFormat)` is true. Build and smoke-test NV12 before testing any compressed device mode.

- [ ] **Step 4: Commit**

```powershell
git add CMakeLists.txt src/video/CompressedDecoder.* src/main.cpp
git commit -m "refactor: extract compressed video decoder"
```

---

### Task 8: Extract Runtime Statistics, OSD Text, and D3D11 Renderer

**Files:**
- Create: `src/diagnostics/RuntimeStats.h/.cpp`
- Create: `src/diagnostics/OsdTextBuilder.h/.cpp`
- Create: `src/video/D3D11Renderer.h/.cpp`
- Modify: `src/main.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: atomic counter groups and immutable snapshot; `BuildRuntimeOsdText(snapshot, runtimeInfo)`; renderer `Initialize`, `RenderLatest`, `Resize`, `TestOcclusion`, `Recover`, `Shutdown`.
- Consumes: `LatestVideoFrame`, optional `CompressedDecoder`, settings snapshot, HWND, runtime stats.

- [ ] **Step 1: Group atomics without changing memory ordering**

Move video/audio/OSD counters into `RuntimeStats`. Keep each existing `load`, `store`, `fetch_add`, and memory order equivalent. Add `RuntimeStatsSnapshot Snapshot() const` for UI/OSD reads; never take a mutex across all counters.

- [ ] **Step 2: Extract OSD text formatting**

Move `FormatAudioErrorAge`, `BuildRuntimeOsdText`, and FPS-rate calculation. Pass snapshots and display dimensions rather than reading unrelated globals.

- [ ] **Step 3: Move renderer as a mechanical extraction**

Move `DirectD3D11Renderer` to `D3D11Renderer`. Preserve:

```text
Acquire newest sample -> select next of 3 upload surfaces -> UpdateSubresource1(COPY_DISCARD) or fallback -> VideoProcessorBlt -> overlay -> Present
```

Do not introduce a renderer command queue, shared_ptr frame wrapper, or additional decoded-frame copy.

- [ ] **Step 4: Preserve recovery and occlusion behavior**

Keep three recovery attempts with existing delays and renderer-only resource rebuild. Keep `DXGI_PRESENT_TEST` during occlusion and do not stop the graph or WASAPI during graphics recovery.

- [ ] **Step 5: Verify hot-path shape and build**

Use `rg` to confirm `Present`, `VideoProcessorBlt`, and raw upload each have one normal-path call site and no new container of video frames exists:

```powershell
rg -n "Present\(|VideoProcessorBlt|UpdateSubresource|deque<.*Frame|queue<.*Frame" src
```

Then run the verifier and NV12/YUY2 smoke tests.

- [ ] **Step 6: Commit**

```powershell
git add CMakeLists.txt src/diagnostics src/video/D3D11Renderer.* src/main.cpp
git commit -m "refactor: isolate D3D11 rendering and runtime stats"
```

---

### Task 9: Extract Window Geometry and Viewer Window

**Files:**
- Create: `src/ui/WindowSizing.h/.cpp`
- Create: `src/ui/ViewerWindow.h/.cpp`
- Modify: `src/main.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: pure/Win32 geometry helpers and `ViewerWindow::Create`, `Show`, `SetTitle`, `ToggleFullscreen`, `Close`, `HandleMessage`.
- Consumes: settings reference, renderer resize callback, volume/OSD/background-mute commands.

- [ ] **Step 1: Extract window calculations**

Move DPI, client/outer size, relative scaling, position restore/persist, snap, aspect constraint, and monitor-resolution matching functions. Move `WindowSnapState` with them. Preserve constants and rounding exactly.

- [ ] **Step 2: Extract viewer message handling**

Move `WndProc`, `VideoHostSubclassProc`, fullscreen state, hit testing, OSD toggle, mouse-wheel volume, and background activation handling. Use `GWLP_USERDATA` to recover the `ViewerWindow*`; keep Win32 callback functions thin.

- [ ] **Step 3: Verify UI behavior**

Check F11, Esc semantics, Tab, mouse wheel, Shift snap bypass, pixel-perfect fixed client size, resizable aspect lock, DPI movement, and saved position. Run full verifier.

- [ ] **Step 4: Commit**

```powershell
git add CMakeLists.txt src/ui/WindowSizing.* src/ui/ViewerWindow.* src/main.cpp
git commit -m "refactor: extract viewer window behavior"
```

---

### Task 10: Extract UI Strings and Settings Window

**Files:**
- Create: `src/ui/UiStrings.h`
- Create: `src/ui/SettingsWindow.h/.cpp`
- Modify: `src/main.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: `SettingsWindow::Show(HINSTANCE, AppSettings&) -> bool`; selected language lookup; settings UI state private to `.cpp`.
- Consumes: device/endpoint enumerators, mode probing, capture-audio preflight, settings model.

- [ ] **Step 1: Extract bilingual strings**

Move UI text arrays, `IsEnglishUi`, and selection helpers without changing string contents or ordering.

- [ ] **Step 2: Move settings state and layout**

Move `SettingsDialogState`, control IDs, layout, visibility, tooltips, combo population, endpoint status, mode capability status, monitor following, validation, and `SettingsWndProc`.

- [ ] **Step 3: Keep preflight read-only**

Ensure capture-audio preflight only enumerates selected-filter output pins and mode probing only calls `IAMStreamConfig::GetStreamCaps`; neither may build or run the capture graph.

- [ ] **Step 4: Verify settings behavior**

Test Korean, English, Auto language; essential/advanced collapse; raw/compressed visibility; device/resolution/FPS changes; internal versus separate capture audio; invalid selection blocking; direct startup and Shift override.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt src/ui/UiStrings.h src/ui/SettingsWindow.* src/main.cpp
git commit -m "refactor: extract startup settings window"
```

---

### Task 11: Extract CaptureGraph and Application; Eliminate Remaining Globals

**Files:**
- Create: `src/capture/CaptureGraph.h/.cpp`
- Create: `src/app/AppContext.h`
- Create: `src/app/Application.h/.cpp`
- Modify: `src/main.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: `CaptureGraph::Build`, `Start`, `Stop`, `LastError`; `Application::Run`, `StartViewer`, `StopViewer`, `ReopenSettings`.
- Consumes: all previously extracted concrete modules.

- [ ] **Step 1: Extract single graph ownership**

Move the remaining DirectShow construction from `UnifiedCaptureRenderLoop` into `CaptureGraph`. It must create exactly one Filter Graph and one selected capture-filter instance, attach both callbacks, and expose start/stop without owning renderer or WASAPI.

- [ ] **Step 2: Define explicit lifetime order**

Implement `Application::StartViewer` in this order:

```text
create viewer window -> initialize renderer -> create callbacks -> build graph -> start WASAPI -> run graph -> render loop
```

Implement shutdown in this order:

```text
mark stopping -> stop graph/callback production -> signal frame/audio waits -> stop and join WASAPI -> release graph/callbacks -> shutdown renderer -> destroy window
```

If existing COM apartment ownership requires a narrower order, preserve the existing owning thread and document it beside the code.

- [ ] **Step 3: Introduce AppContext only for genuinely shared state**

`AppContext` contains settings, runtime stats, running/restart/failure atomics, and active device display names. Renderer, graph, windows, and audio renderer remain owned members of `Application`, not pointers hidden in `AppContext`.

- [ ] **Step 4: Reduce main.cpp to entry point**

Keep resource includes and the following logical body only:

```cpp
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int show) {
    Application app(instance, commandLine, show);
    return app.Run();
}
```

- [ ] **Step 5: Audit remaining globals**

Run:

```powershell
rg -n "^static (std::atomic|std::mutex|std::wstring|AppSettings|PcmRing|Latest|DirectD3D)" src
```

Expected: only translation-unit constants or intentionally file-local singleton-free state; no process-wide mutable capture, renderer, settings, or audio globals.

- [ ] **Step 6: Verify and commit**

Run all tests and full verifier, then smoke-test startup, direct startup, F2 return, initialization failure return, and clean exit. Commit:

```powershell
git add CMakeLists.txt src/app src/capture/CaptureGraph.* src/main.cpp
git commit -m "refactor: compose modules through application lifecycle"
```

---

### Task 12: Final Regression, Latency Comparison, and Documentation

**Files:**
- Modify: `docs/refactor-baseline-v1.0.6.2.md`
- Modify: `DESIGN.txt`
- Modify: `BUILD_INFO.txt`
- Modify: `README.md`
- Modify: `README.ko.md`

**Interfaces:**
- Consumes: completed modular executable and Task 1 baseline.
- Produces: recorded build/behavior/latency evidence and updated source-layout documentation.

- [ ] **Step 1: Run clean verification**

Configure into a new, non-destructively named directory:

```powershell
cmake -S . -B build-refactor-final -A x64
cmake --build build-refactor-final --config Release
ctest --test-dir build-refactor-final -C Release --output-on-failure
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer diff --check
```

Expected: all commands exit 0 and `/W4` produces no new warnings.

- [ ] **Step 2: Repeat the baseline matrix**

Run the same capture device, mode, monitor, presentation, audio mode, drift setting, and duration used in Task 1 three times. Add a post-refactor table beside the original table.

- [ ] **Step 3: Apply completion criteria**

The refactor passes only when:

- negotiated resolution/format/FPS are identical;
- latest-only replacement behavior remains active;
- no systematic increase in captured-to-Present backlog appears;
- callback-to-Present values remain within baseline run-to-run noise;
- no new repeated underrun/overrun appears;
- Shared/Exclusive, drift Off/On, F2, F11, Tab, DPI, snap, and recovery behavior pass.

If results fail, use `superpowers:systematic-debugging`, identify the first regressing task/commit, and fix the cause. Do not add buffering to mask a regression.

- [ ] **Step 4: Update documentation**

Add the new source map and build/test command to both READMEs. Add a design entry stating the modularization is behavior-preserving and latest-only. Add build evidence and hardware comparison to `BUILD_INFO.txt`; do not claim hardware verification if Task 1 or Task 12 hardware runs were unavailable.

- [ ] **Step 5: Final audit**

Run:

```powershell
rg -n "deque<.*(Frame|Sample)|queue<.*(Frame|Sample)|std::async|per-frame" src
git -c safe.directory=D:/workspace/LowLatencyCaptureViewer status --short
```

Review every match and separately read all edited documentation for incomplete
sections. Expected: no video queue, unplanned async hop, incomplete section,
generated binary, or machine-specific settings file.

- [ ] **Step 6: Commit**

```powershell
git add README.md README.ko.md DESIGN.txt BUILD_INFO.txt docs/refactor-baseline-v1.0.6.2.md
git commit -m "docs: record modularization verification"
```

---

## Final Definition of Done

- `src/main.cpp` contains only application entry wiring.
- Every target file in the file map exists and has one documented responsibility.
- Unit tests cover settings persistence, PCM ring behavior, drift-resampler bounds, and capacity-one latest-video semantics.
- Clean Release x64 build and all CTest targets pass.
- No extra video queue, frame copy, per-frame allocation, or hot-path logging was introduced.
- Hardware comparison is recorded honestly and meets Task 12 criteria.
- Existing UI, settings, device selection, error recovery, and shortcuts behave identically.
