# Audio Mixer UI Polish Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Deliver a resizable, readable Light/Dark audio mixer with exact Master/L/R numeric input, visible spectrum bars, live endpoint text, complete help/smoke evidence, and no change to the minimum-latency audio topology.

**Architecture:** Pure policy functions own DPI-scaled layout, gain-input validation, theme persistence, and display mapping so they can be tested without a window or capture device. `AudioMixerWindow` consumes those policies on the UI thread; `WasapiRenderer` publishes only a cheap endpoint-name generation and is queried by the UI only when that generation changes. The DirectShow callback, single `PcmRingBuffer`, resampler topology, and WASAPI packet flow remain authoritative and unchanged.

**Tech Stack:** C++20, Win32, Common Controls, DirectShow, WASAPI, CMake 3.24+, Visual Studio 2022 x64, CTest.

## Global Constraints

- Preserve exactly one playback `PcmRingBuffer`.
- Add no playback PCM queue, whole-packet PCM copy, playback thread, input resampler, automatic buffer increase, or graph/endpoint restart for UI changes.
- Add no wait, mutex, allocation, file I/O, FFT, formatting, or retry to `AudioCaptureCallback::SampleCB`.
- Add no allocation, file I/O, FFT, or new wait to the WASAPI packet loop.
- Keep FFT, dB mapping, smoothing, text formatting, theme switching, and layout on the UI thread.
- Minimized playback continues while spectrum sampling and peak publication are disabled.
- Hardware latency remains user-measured; app-internal latency must not be described as end-to-end latency.
- Execute Tasks 1-7 strictly in order. Do not begin the next task with an unresolved Critical or Important review finding.

## Execution environment

Run every command from `D:\workspace\LowLatencyCaptureViewer` in PowerShell.
Define the bundled Visual Studio CMake tools once before Task 1:

```powershell
$CMakeBin = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
$CMake = Join-Path $CMakeBin 'cmake.exe'
$CTest = Join-Path $CMakeBin 'ctest.exe'
if (-not (Test-Path -LiteralPath build\CMakeCache.txt)) {
    & $CMake -S . -B build -G "Visual Studio 17 2022" -A x64
}
```

Tasks 1-6 use `build` for fast RED/GREEN cycles. Task 7 deliberately creates a
separate, never-before-configured directory for final evidence.

---

## File structure

- `src/app/AppTypes.h`: owns the persisted `AudioMixerTheme` enum.
- `src/config/AppSettings.h`: owns the selected mixer theme with a Light default.
- `src/config/SettingsStore.cpp`: reads and writes the theme without breaking legacy INI files.
- `src/ui/AudioMixerUiPolicy.h/.cpp`: owns pure layout and gain-entry policies.
- `src/audio/SpectrumAnalyzer.h/.cpp`: owns the fixed FFT and display-only dB mapping.
- `src/audio/WasapiRenderer.h/.cpp`: publishes endpoint-name change generation outside the packet hot path.
- `src/ui/AudioMixerWindow.h/.cpp`: owns Win32 mixer controls, resizing, themes, painting, and endpoint-name refresh.
- `src/ui/SettingsDialogState.h` and `src/ui/SettingsDialog.cpp`: expose the audio-only help command in shared settings.
- `src/app/Application.cpp`: wires the renderer to the mixer and emits complete smoke evidence.
- Existing focused tests are extended rather than creating overlapping test binaries.

---

### Task 1: Persist the Mixer Theme

**Files:**
- Modify: `src/app/AppTypes.h`
- Modify: `src/config/AppSettings.h`
- Modify: `src/config/SettingsStore.cpp`
- Modify: `tests/SettingsRoundTrip.cpp`

**Interfaces:**
- Produces: `enum class AudioMixerTheme { Light, Dark };`
- Produces: `AppSettings::audioMixerTheme`, defaulting to `AudioMixerTheme::Light`.
- Produces INI key: `[Audio] MixerTheme=Light|Dark`.

- [ ] **Step 1: Add failing default, round-trip, and malformed-value tests**

Add the field to `AssertEqual`, set `expected.audioMixerTheme` to Dark, assert an empty legacy INI loads Light, and write an invalid value before asserting fallback to Light:

```cpp
REQUIRE(fresh.audioMixerTheme == AudioMixerTheme::Light);

expected.audioMixerTheme = AudioMixerTheme::Dark;
REQUIRE(actual.audioMixerTheme == AudioMixerTheme::Dark);

REQUIRE(WritePrivateProfileStringW(
    L"Audio", L"MixerTheme", L"Unknown", path.c_str()) != 0);
REQUIRE(LoadSettingsFrom(path).audioMixerTheme == AudioMixerTheme::Light);
```

- [ ] **Step 2: Run the focused test and verify RED**

Run:

```powershell
& $CMake --build build --config Release --target SettingsRoundTrip
```

Expected: compilation fails because `AudioMixerTheme` and
`AppSettings::audioMixerTheme` do not exist.

- [ ] **Step 3: Add the enum, setting, and exact INI conversion**

Add:

```cpp
enum class AudioMixerTheme { Light, Dark };
```

and:

```cpp
AudioMixerTheme audioMixerTheme = AudioMixerTheme::Light;
```

Read the key with default `Light`, accept only case-insensitive `Dark` as Dark,
and write exactly `Light` or `Dark`. Do not reinterpret malformed values as
Dark.

- [ ] **Step 4: Build and run the focused test**

```powershell
& $CMake --build build --config Release --target SettingsRoundTrip
& $CTest --test-dir build -C Release -R '^SettingsRoundTrip$' --output-on-failure
```

Expected: one selected test passes.

- [ ] **Step 5: Commit Task 1**

```powershell
git add src/app/AppTypes.h src/config/AppSettings.h src/config/SettingsStore.cpp tests/SettingsRoundTrip.cpp
git commit -m "feat: persist audio mixer theme"
```

---

### Task 2: Define Resizable Layout and Exact Gain Policies

**Files:**
- Modify: `src/ui/AudioMixerUiPolicy.h`
- Modify: `src/ui/AudioMixerUiPolicy.cpp`
- Modify: `tests/AudioMixerUiPolicyTests.cpp`

**Interfaces:**
- Produces: `AudioMixerSizePolicy CalculateAudioMixerSizePolicy(bool diagnosticsVisible, UINT dpi) noexcept`.
- Produces: `AudioMixerLayout CalculateAudioMixerLayout(bool diagnosticsVisible, UINT dpi, SIZE clientSize) noexcept`.
- Produces: `std::optional<int> ParseAudioGainPercent(std::wstring_view text) noexcept`.
- Produces: `int AdjustAudioGainPercent(int current, UINT virtualKey) noexcept`.

- [ ] **Step 1: Replace fixed-size assertions with failing minimum/default/growth tests**

Define the expected API in the test. At 96 DPI require a collapsed minimum
client size of at least 720 x 440 DIP and an expanded minimum tall enough for
the diagnostics panel. Verify 144-DPI values are exactly DPI-scaled. For both
minimum and a larger client, assert these rectangles do not intersect:

```cpp
REQUIRE(!Intersects(layout.connectionRect, layout.clipRect));
REQUIRE(!Intersects(layout.inputRect, layout.meterRect));
REQUIRE(!Intersects(layout.outputRect, layout.meterRect));
REQUIRE(!Intersects(layout.meterRect, layout.spectrumRect));
REQUIRE(!Intersects(layout.spectrumRect, layout.diagnosticsRect));
REQUIRE(large.spectrumRect.right - large.spectrumRect.left >
        small.spectrumRect.right - small.spectrumRect.left);
REQUIRE(large.spectrumRect.bottom - large.spectrumRect.top >
        small.spectrumRect.bottom - small.spectrumRect.top);
```

Also assert all rectangles remain within the supplied client size.

- [ ] **Step 2: Add failing gain parsing and keyboard-step tests**

```cpp
REQUIRE(ParseAudioGainPercent(L"0") == 0);
REQUIRE(ParseAudioGainPercent(L"137") == 137);
REQUIRE(ParseAudioGainPercent(L"250") == 200);
REQUIRE(ParseAudioGainPercent(L"-5") == 0);
REQUIRE(!ParseAudioGainPercent(L""));
REQUIRE(!ParseAudioGainPercent(L"12x"));
REQUIRE(AdjustAudioGainPercent(100, VK_UP) == 101);
REQUIRE(AdjustAudioGainPercent(100, VK_DOWN) == 99);
REQUIRE(AdjustAudioGainPercent(195, VK_NEXT) == 185);
REQUIRE(AdjustAudioGainPercent(195, VK_PRIOR) == 200);
```

- [ ] **Step 3: Build and verify RED**

```powershell
& $CMake --build build --config Release --target AudioMixerUiPolicyTests
```

Expected: compilation fails because the new policy types/functions and layout
rectangles do not exist.

- [ ] **Step 4: Implement the pure policies**

Add explicit rectangles for gain rows, commands, connection, input, output,
clip, meters, spectrum, and diagnostics. Base calculations on the supplied
client rectangle, not a fixed return size. Keep constants in DIP and scale
once with `MulDiv`. `ParseAudioGainPercent` must reject partial/nondecimal
text and clamp a complete signed integer to 0-200. Keyboard adjustment clamps
after applying ±1 or ±10.

- [ ] **Step 5: Run focused tests**

```powershell
& $CMake --build build --config Release --target AudioMixerUiPolicyTests
& $CTest --test-dir build -C Release -R '^AudioMixerUiPolicyTests$' --output-on-failure
```

Expected: one selected test passes.

- [ ] **Step 6: Commit Task 2**

```powershell
git add src/ui/AudioMixerUiPolicy.h src/ui/AudioMixerUiPolicy.cpp tests/AudioMixerUiPolicyTests.cpp
git commit -m "feat: define resizable mixer layout policies"
```

---

### Task 3: Implement Resizing, Gain Edits, and Light/Dark Rendering

**Files:**
- Modify: `src/ui/AudioMixerWindow.cpp`
- Modify: `src/ui/AudioMixerWindow.h`
- Modify: `tests/AudioMixerUiPolicyTests.cpp`

**Interfaces:**
- Consumes: Task 1 `AppSettings::audioMixerTheme`.
- Consumes: Task 2 size, layout, parse, and keyboard-adjust policies.
- Preserves: `AudioMixControls::Set(const AudioMixSnapshot&)` as the only live gain publication path.

- [ ] **Step 1: Add failing UI-state policy assertions**

Add pure assertions that the theme button describes the opposite action and
that a committed numeric value is the same value sent to the slider:

```cpp
REQUIRE(AudioMixerThemeActionLabel(AudioMixerTheme::Light) == L"어둡게");
REQUIRE(AudioMixerThemeActionLabel(AudioMixerTheme::Dark) == L"밝게");
REQUIRE(AudioMixerGainTrackbarPosition(137) == 137);
```

- [ ] **Step 2: Build and verify RED**

```powershell
& $CMake --build build --config Release --target AudioMixerUiPolicyTests
```

Expected: compilation fails on the missing theme-label and synchronization
helpers.

- [ ] **Step 3: Add the minimal pure helpers and verify GREEN**

Implement the helpers in `AudioMixerUiPolicy.cpp`, then run:

```powershell
& $CMake --build build --config Release --target AudioMixerUiPolicyTests
& $CTest --test-dir build -C Release -R '^AudioMixerUiPolicyTests$' --output-on-failure
```

- [ ] **Step 4: Replace fixed creation/style and layout wiring**

Use:

```cpp
DWORD style = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
```

Handle `WM_GETMINMAXINFO` using the DPI-scaled minimum client policy converted
through `AdjustWindowRectExForDpi`. On non-minimized `WM_SIZE`, pass the actual
client size to `CalculateAudioMixerLayout` and reposition every child. Keep the
user-selected size when Tab toggles diagnostics; if the current client is
below the expanded minimum, enlarge only enough to fit. Do not force the
default size after normal user resize.

- [ ] **Step 5: Add Master/L/R numeric edits and synchronize both directions**

Create three `EDIT` controls with `ES_NUMBER | WS_TABSTOP` beside the sliders.
Subclass them to commit on Enter/focus loss and handle Up/Down/Page Up/Page
Down through `AdjustAudioGainPercent`. Use a guard flag while calling
`SetWindowTextW` so programmatic synchronization cannot recursively publish.
Invalid/empty text restores the corresponding value from
`AudioMixControls::Load`. A successful commit updates the edit, trackbar,
`AppSettings`, and then calls the existing `AudioMixControls::Set` once.

- [ ] **Step 6: Add theme resources and immediate toggle**

Store light/dark brushes in window `State`, recreate them only on theme change,
and delete them in `WM_NCDESTROY`. Cover static/edit/control colors through
the relevant `WM_CTLCOLOR*` handlers. Apply `SetWindowTheme` to edit, combo,
button, and trackbar controls and redraw the frame and children. The theme
button changes `settings.audioMixerTheme`, refreshes its action label, and
invalidates the mixer without calling capture or renderer APIs.

- [ ] **Step 7: Build the application and focused test**

```powershell
& $CMake --build build --config Release --target AudioMixerUiPolicyTests LowLatencyCaptureViewer
& $CTest --test-dir build -C Release -R '^AudioMixerUiPolicyTests$' --output-on-failure
```

Expected: build succeeds and the focused test passes.

- [ ] **Step 8: Commit Task 3**

```powershell
git add src/ui/AudioMixerWindow.h src/ui/AudioMixerWindow.cpp src/ui/AudioMixerUiPolicy.h src/ui/AudioMixerUiPolicy.cpp tests/AudioMixerUiPolicyTests.cpp
git commit -m "feat: add resizable themed audio mixer controls"
```

---

### Task 4: Make the 24-Bar Spectrum Visibly Useful

**Files:**
- Modify: `src/audio/SpectrumAnalyzer.h`
- Modify: `src/audio/SpectrumAnalyzer.cpp`
- Modify: `tests/SpectrumAnalyzerTests.cpp`
- Modify: `src/ui/AudioMixerWindow.cpp`

**Interfaces:**
- Produces: `float MapSpectrumMagnitudeForDisplay(float magnitude) noexcept`.
- Preserves: `CalculateSpectrumBars(...)->std::array<float, 24>` bounded to `0.0f..1.0f`.

- [ ] **Step 1: Add failing dB-map tests**

```cpp
REQUIRE(MapSpectrumMagnitudeForDisplay(0.0f) == 0.0f);
REQUIRE(MapSpectrumMagnitudeForDisplay(0.0001f) == 0.0f);
const float quiet = MapSpectrumMagnitudeForDisplay(0.001f);
const float normal = MapSpectrumMagnitudeForDisplay(0.1f);
REQUIRE(quiet > 0.0f && quiet < normal);
REQUIRE(normal < 1.0f);
REQUIRE(MapSpectrumMagnitudeForDisplay(1.0f) == 1.0f);
```

Add a low-amplitude 1 kHz fixture and require at least one nonzero output bar,
while silence remains all zero and every bar remains bounded.

- [ ] **Step 2: Build and verify RED**

```powershell
& $CMake --build build --config Release --target SpectrumAnalyzerTests
```

Expected: compilation fails because the display mapping function is missing.

- [ ] **Step 3: Implement bounded display-only dB mapping**

Use a fixed `-72 dB` floor and `0 dB` ceiling:

```cpp
float MapSpectrumMagnitudeForDisplay(float magnitude) noexcept {
    if (!(magnitude > 0.0f)) return 0.0f;
    const float db = 20.0f * std::log10(magnitude);
    return std::clamp((db + 72.0f) / 72.0f, 0.0f, 1.0f);
}
```

Apply the map after each band's existing FFT magnitude aggregation. This is
UI-called analyzer work and must not change `SpectrumSampleTap::ObserveStereo`.

- [ ] **Step 4: Update smoothing and physical-pixel painting**

Use faster attack and slower decay on the UI timer. When a mapped bar is
nonzero, paint at least one physical pixel; silence paints zero. Derive all bar
dimensions from the current `spectrumRect` and preserve exactly 24 bars.

- [ ] **Step 5: Run focused tests and build**

```powershell
& $CMake --build build --config Release --target SpectrumAnalyzerTests LowLatencyCaptureViewer
& $CTest --test-dir build -C Release -R '^SpectrumAnalyzerTests$' --output-on-failure
```

- [ ] **Step 6: Commit Task 4**

```powershell
git add src/audio/SpectrumAnalyzer.h src/audio/SpectrumAnalyzer.cpp tests/SpectrumAnalyzerTests.cpp src/ui/AudioMixerWindow.cpp
git commit -m "fix: improve audio spectrum visibility"
```

---

### Task 5: Refresh the Output Endpoint Name Only on Change

**Files:**
- Modify: `src/audio/WasapiRenderer.h`
- Modify: `src/audio/WasapiRenderer.cpp`
- Modify: `src/ui/AudioMixerWindow.h`
- Modify: `src/ui/AudioMixerWindow.cpp`
- Modify: `src/app/Application.cpp`
- Modify: `tests/AudioMixerUiPolicyTests.cpp`

**Interfaces:**
- Produces: `uint64_t WasapiRenderer::ActiveEndpointGeneration() const noexcept`.
- Changes: `AudioMixerRuntime` gains optional `WasapiRenderer* renderer` and retains a copied fallback `outputName` for smoke mode.
- Produces: `bool ShouldRefreshEndpointName(uint64_t observed, uint64_t published) noexcept`.

- [ ] **Step 1: Add a failing generation policy test**

```cpp
REQUIRE(!ShouldRefreshEndpointName(7, 7));
REQUIRE(ShouldRefreshEndpointName(7, 8));
```

- [ ] **Step 2: Build and verify RED**

```powershell
& $CMake --build build --config Release --target AudioMixerUiPolicyTests
```

Expected: compilation fails on the missing helper.

- [ ] **Step 3: Implement the pure helper and renderer generation**

Add `std::atomic<uint64_t> endpointNameGeneration_{0};`. In
`SetActiveEndpointName`, compare under the existing mutex; only when the string
changes, assign it and `fetch_add(1, std::memory_order_release)`. The accessor
uses an acquire load. Do not read or update the generation in the packet-fill
body.

- [ ] **Step 4: Wire change-only UI refresh**

Initialize the mixer's observed generation at window creation. During the
existing 50 ms UI refresh, first load the generation. Only if it differs call
`ActiveEndpointName()`, update the UI-owned `outputName`, and store the observed
generation. Smoke mode passes `nullptr` and continues using its synthetic
copied name.

- [ ] **Step 5: Build and run focused tests**

```powershell
& $CMake --build build --config Release --target AudioMixerUiPolicyTests LowLatencyCaptureViewer
& $CTest --test-dir build -C Release -R '^AudioMixerUiPolicyTests$' --output-on-failure
```

- [ ] **Step 6: Commit Task 5**

```powershell
git add src/audio/WasapiRenderer.h src/audio/WasapiRenderer.cpp src/ui/AudioMixerWindow.h src/ui/AudioMixerWindow.cpp src/app/Application.cpp src/ui/AudioMixerUiPolicy.h src/ui/AudioMixerUiPolicy.cpp tests/AudioMixerUiPolicyTests.cpp
git commit -m "fix: refresh mixer endpoint name on change"
```

---

### Task 6: Close the Help and Smoke-Evidence Gaps

**Files:**
- Modify: `src/ui/SettingsDialogState.h`
- Modify: `src/ui/SettingsDialog.cpp`
- Modify: `src/ui/AudioOnlyHelp.h`
- Modify: `src/ui/AudioOnlyHelp.cpp`
- Modify: `src/app/Application.cpp`
- Modify: `tests/ApplicationTests.cpp`

**Interfaces:**
- Consumes: the existing versioned `ShowAudioOnlyHelp` content.
- Produces: `AudioMixerSmokeAbsenceMarkers()` returning the exact seven expected marker lines for deterministic testing.

- [ ] **Step 1: Add a failing exact marker test**

Expose a small application policy helper and assert the returned text contains
exactly these entries:

```text
capture-graph=not-created
video-pin=not-created
media-foundation-decoder=not-created
d3d11=not-created
swapchain=not-created
video-processor-blt=not-called
present=not-called
```

Also require each token occurs once.

- [ ] **Step 2: Build and verify RED**

```powershell
& $CMake --build build --config Release --target ApplicationTests
```

Expected: compilation fails because `AudioMixerSmokeAbsenceMarkers` is missing.

- [ ] **Step 3: Implement marker policy and use it in smoke mode**

Put the constant marker text in the existing launch/application-policy module
linked by `ApplicationTests`; have `RunAudioMixerSmoke` write that exact text
before creating the synthetic mixer. Do not infer absence from later runtime
state.

- [ ] **Step 4: Add the settings help control**

Add a dedicated `오디오 전용 도움말` button to `SettingsDialogState` and the
settings layout. Show it only when AudioOnly is selected. On click, call the
same `ShowAudioOnlyHelp` content used by the mixer. Refactor the help API with
an explicit `AudioOnlyHelpInvocation::FirstRun|Manual` argument so manual help
does not change `audioOnlyHelpVersionSeen`; only the first-run Yes action may
persist suppression.

- [ ] **Step 5: Build and run focused tests**

```powershell
& $CMake --build build --config Release --target ApplicationTests LowLatencyCaptureViewer
& $CTest --test-dir build -C Release -R '^ApplicationTests$' --output-on-failure
```

- [ ] **Step 6: Run the smoke executable and inspect exact evidence**

```powershell
& .\build\Release\LowLatencyCaptureViewer.exe --audio-mixer-smoke-test
Get-Content .\build\Release\audio-mixer-smoke-test.log
```

Expected: the process exits after approximately ten seconds with
`result=success`, and all seven absence markers appear exactly once.

- [ ] **Step 7: Commit Task 6**

```powershell
git add src/ui/SettingsDialogState.h src/ui/SettingsDialog.cpp src/ui/AudioOnlyHelp.h src/ui/AudioOnlyHelp.cpp src/app/Application.cpp src/app/ApplicationPolicy.h src/app/ApplicationPolicy.cpp tests/ApplicationTests.cpp
git commit -m "fix: complete audio mixer help and smoke evidence"
```

---

### Task 7: Fresh Verification, Latency Audit, and Handoff

**Files:**
- Modify: `BUILD_INFO.txt`
- Modify: `README.md`
- Modify: `README.ko.md`

**Interfaces:**
- Consumes: completed Tasks 1-6 in this plan.
- Produces: a fresh build directory, complete test evidence, hot-path audit, and user manual-test checklist.

- [ ] **Step 1: Establish tool paths and a new build-directory name**

```powershell
$CMakeBin = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
$CMake = Join-Path $CMakeBin 'cmake.exe'
$CTest = Join-Path $CMakeBin 'ctest.exe'
$FreshBuild = 'build-audio-mixer-ui-final'
if (Test-Path -LiteralPath $FreshBuild) { throw "$FreshBuild already exists" }
```

Expected: the directory does not exist; do not delete or reuse it to make this
check pass.

- [ ] **Step 2: Fresh configure and Release build**

```powershell
& $CMake -S . -B $FreshBuild -G "Visual Studio 17 2022" -A x64
& $CMake --build $FreshBuild --config Release
```

Expected: configure and all Release targets exit 0 with no compiler errors.

- [ ] **Step 3: Run the complete CTest suite and whitespace check**

```powershell
& $CTest --test-dir $FreshBuild -C Release --output-on-failure
git diff --check
```

Expected: all registered tests pass and `git diff --check` emits no errors.

- [ ] **Step 4: Run the final mixer smoke test from the fresh build**

```powershell
& ".\$FreshBuild\Release\LowLatencyCaptureViewer.exe" --audio-mixer-smoke-test
Get-Content ".\$FreshBuild\Release\audio-mixer-smoke-test.log"
```

Expected: `result=success`, UI refresh evidence, and all seven forbidden-path
absence markers.

- [ ] **Step 5: Perform the source-based minimum-latency audit**

Run:

```powershell
rg -n "PcmRingBuffer ring|\.Push\(|\.Pop\(|CalculateSpectrumBars|Logger|VideoProcessorBlt\(|->Present\(" src
git diff aa64351 -- src/capture/AudioCaptureCallback.cpp src/audio/PcmRingBuffer.cpp src/audio/DriftResampler.cpp
git diff aa64351 -- src/audio/WasapiRenderer.cpp
```

Required findings:

- exactly one owned playback ring in `ApplicationState`;
- callback still performs the lossy fixed spectrum observation followed by
  unconditional `ring.Push` with no new wait/allocation/I/O/FFT;
- no added playback queue, whole-packet PCM copy, thread, input resampler, or
  automatic buffer increase;
- endpoint generation changes only endpoint initialization/name publication,
  not packet-fill topology;
- FFT and text/log formatting remain UI/non-real-time only;
- the video path still has one upload, one `VideoProcessorBlt`, and one real
  `Present` per displayed frame.

- [ ] **Step 6: Update user/build documentation**

Add matching Korean and English statements that the audio mixer is freely
resizable above a safe minimum, Master/L/R accept exact 0-200 percent numeric
values, and the mixer Light/Dark selection persists. Record the fresh build
directory name, Release configuration, and exact passed/total CTest count in
`BUILD_INFO.txt`. Preserve the existing statement that hardware measurements
are `사용자 측정 대기`; do not alter or invent latency numbers.

- [ ] **Step 7: Commit documentation evidence**

```powershell
git add BUILD_INFO.txt README.md README.ko.md
git commit -m "docs: record audio mixer UI verification"
```

- [ ] **Step 8: Prepare the user's manual verification checklist**

Ask the user to run the fresh executable and verify:

1. default window has no overlap with long Line In and speaker names;
2. horizontal and vertical resizing preserve all controls;
3. minimum size cannot become smaller than the safe layout;
4. Light/Dark switches immediately and survives restart;
5. Master/L/R show exact percentages and accept typed, arrow, and Page values;
6. normal game audio produces visible 24-bar spectrum activity;
7. minimize keeps audio playing and restore resumes visualization;
8. Tab diagnostics fit and reset works;
9. changing the default output endpoint updates the displayed output name;
10. audio remains subjectively correct in the rhythm-game test.

- [ ] **Step 9: Request one independent cumulative review**

Reviewer focus:

- UI regions and DPI/minimum sizing;
- numeric input validation and settings persistence;
- theme GDI resource ownership and control readability;
- spectrum visibility without callback/WASAPI work;
- change-only endpoint-name synchronization and object lifetime;
- settings help and smoke evidence;
- one-ring/no-copy/no-wait minimum-latency invariants.

Resolve every Critical or Important finding and rerun Steps 2-5 before asking
the user for final hardware confirmation.

---

## Plan self-review checklist

- Spec coverage: resizing, minimum/default sizes, DPI, separate device rows,
  meter/clip separation, numeric Master/L/R entry, persisted themes, spectrum
  visibility, settings help, endpoint refresh, smoke markers, fresh build, and
  user verification all have explicit owners.
- Hot-path coverage: no task asks for callback waits, allocation, file I/O,
  FFT, formatting, extra PCM queues/copies/threads/resamplers, or WASAPI packet
  waits/allocations.
- Type consistency: `AudioMixerTheme`, `AudioMixerSizePolicy`, expanded
  `AudioMixerLayout`, gain helpers, endpoint generation, and smoke marker APIs
  are introduced before their consumers.
- Test sequence: every production behavior change has a focused failing test
  before implementation, followed by focused GREEN and final full-suite
  verification.
- Truthfulness: supplied 22-42 ms/29.5 ms values remain explicitly
  app-internal; no total hardware latency claim is added.
