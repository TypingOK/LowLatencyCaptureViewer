# Non-blocking Capture-Audio Compatibility Warning Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Allow either run mode to start after an unavailable capture-audio probe while showing a complete, readable localized warning.

**Architecture:** Keep capture-format probing as an advisory settings result. Move Start eligibility into a pure policy that distinguishes missing video capability from unavailable audio format. The settings UI writes explicit two-line status text and reserves a multiline status rectangle in Audio Only mode; no tooltip-only state or real-time path is introduced.

**Tech Stack:** C++20, Win32 static controls, DirectShow probe result, CMake/CTest.

## Global Constraints

- Do not change `AudioCaptureCallback`, `PcmRingBuffer`, compatible conversion, WASAPI, or video callback/rendering code.
- Keep the single `ApplicationState` playback ring and all current runtime graph-failure dialogs.
- Unsupported 48 kHz input is advisory in settings; missing video capability still blocks Video + Audio.
- Status text must be complete by explicit line breaks at 96 and 144 DPI; no hover-only information is required.

---

### Task 1: Start-eligibility policy

**Files:**
- Modify: `src/app/ApplicationPolicy.h`, `src/app/ApplicationPolicy.cpp`
- Modify: `tests/ApplicationPolicyTests.cpp`

**Interfaces:**
- Consumes: `RunMode`, `bool videoAvailable`, `bool audioAvailable`.
- Produces: `bool CanStartCapture(RunMode mode, bool videoAvailable, bool audioAvailable) noexcept`.

- [ ] **Step 1: Write the failing policy assertions**

```cpp
Require(CanStartCapture(RunMode::AudioOnly, false, false));
Require(CanStartCapture(RunMode::VideoAndAudio, true, false));
Require(!CanStartCapture(RunMode::VideoAndAudio, false, true));
```

- [ ] **Step 2: Run the policy target and verify the new assertions fail**

Run:

```powershell
cmake --build build-flexible-48khz-final --config Release --target ApplicationPolicyTests
& .\build-flexible-48khz-final\Release\ApplicationPolicyTests.exe
```

Expected: the pre-existing two-boolean policy either fails the assertions or does not compile with the new signature.

- [ ] **Step 3: Implement the minimal pure policy**

```cpp
bool CanStartCapture(RunMode mode, bool videoAvailable,
                     bool /* audioAvailable */) noexcept {
  return mode == RunMode::AudioOnly || videoAvailable;
}
```

The unused audio parameter documents that format compatibility is advisory;
do not remove the probe itself.

- [ ] **Step 4: Re-run the target and verify the policy passes**

Run the Step 2 command. Expected: exit code 0.

- [ ] **Step 5: Commit the policy and test**

```powershell
git add src/app/ApplicationPolicy.h src/app/ApplicationPolicy.cpp tests/ApplicationPolicyTests.cpp
git commit -m "fix: make capture audio compatibility advisory"
```

### Task 2: Readable settings warning and mode integration

**Files:**
- Modify: `src/ui/SettingsDialog.cpp`, `src/app/ApplicationPolicy.*`
- Modify: `tests/ApplicationPolicyTests.cpp`

**Interfaces:**
- Consumes: `CaptureAudioProbeResult`, `CanStartCapture`, `CalculateCaptureAudioWarningLayout(UINT dpi)`.
- Produces: two-line localized advisory text and mode-aware warning rectangles.

- [ ] **Step 1: Write failing layout and policy tests**

```cpp
for (UINT dpi : {96u, 144u}) {
  const auto warning = CalculateCaptureAudioWarningLayout(dpi);
  Require(warning.audioOnly.top >= MulDiv(136, dpi, 96));
  Require(warning.audioOnly.bottom <= MulDiv(196, dpi, 96));
  Require(warning.audioOnly.left >= MulDiv(505, dpi, 96));
  Require(warning.audioOnly.right <= MulDiv(925, dpi, 96));
}
```

- [ ] **Step 2: Run `ApplicationPolicyTests` and verify the missing layout API fails**

Run the Step 2 command from Task 1. Expected: compiler failure naming
`CalculateCaptureAudioWarningLayout`.

- [ ] **Step 3: Add the fixed-DIP layout policy and multiline control placement**

```cpp
struct CaptureAudioWarningLayout { RECT audioOnly{}; RECT videoAndAudio{}; };
CaptureAudioWarningLayout CalculateCaptureAudioWarningLayout(UINT dpi) noexcept;
```

Use `{505, 140, 925, 188}` for Audio Only and `{505, 278, 925, 326}` for
Video + Audio. Position `videoCapabilityStatus` from this policy only while
showing the audio warning; otherwise preserve the existing video status
position. Create the status static controls without `SS_LEFTNOWORDWRAP` and
write `\r\n` between the headline and detail.

- [ ] **Step 4: Make unsupported input advisory in `UpdateRunModeUi`**

```cpp
const bool videoAvailable = !state->pixelFormats.empty();
EnableWindow(state->startButton,
             CanStartCapture(mode, videoAvailable, probe.available) ? TRUE : FALSE);
```

For an unavailable probe, write a localized first line such as
`"지원하지 않는 오디오 입력"` and second line
`"시작은 가능하지만 소리가 정상적으로 나오지 않을 수 있음 · " + reason`.
Keep successful direct/compatible text unchanged except for explicit line
breaks when necessary.

- [ ] **Step 5: Build and run focused tests**

```powershell
cmake --build build-flexible-48khz-final --config Release --target LowLatencyCaptureViewer ApplicationPolicyTests
& .\build-flexible-48khz-final\Release\ApplicationPolicyTests.exe
```

Expected: application and policy test targets exit 0.

- [ ] **Step 6: Commit UI policy and integration**

```powershell
git add src/ui/SettingsDialog.cpp src/app/ApplicationPolicy.h src/app/ApplicationPolicy.cpp tests/ApplicationPolicyTests.cpp
git commit -m "feat: show nonblocking capture audio warning"
```

### Task 3: Full verification and review

**Files:**
- Modify: `README.md`, `README.ko.md`, `DESIGN.txt`, `docs/release-notes-v1.2.0.md` only if they describe Start as disabled for unavailable capture audio.

**Interfaces:**
- Consumes: completed policy and settings integration.
- Produces: verified advisory behavior without real-time path changes.

- [ ] **Step 1: Correct user-facing documentation if the old blocking claim remains**

```powershell
rg -n "Start is disabled|시작 버튼이 비활성화|disable Start" README.md README.ko.md DESIGN.txt docs/release-notes-v1.2.0.md
```

Replace only active claims with “the application will try to start and warns
that audio may fail or be unusable.”

- [ ] **Step 2: Build all Release targets and run all tests**

```powershell
cmake --build build-flexible-48khz-final --config Release
ctest --test-dir build-flexible-48khz-final -C Release --output-on-failure
```

Expected: all targets build and every CTest passes.

- [ ] **Step 3: Audit the latency boundary and diff hygiene**

```powershell
git diff --check HEAD~2..HEAD
git diff HEAD~2..HEAD -- src/capture/AudioCaptureCallback.cpp src/audio/PcmRingBuffer.cpp src/audio/WasapiRenderer.cpp
```

Expected: whitespace check is clean and the three real-time sources have no
changes.

- [ ] **Step 4: Request independent review**

Review focus: both modes keep Start enabled for unavailable audio but not
unavailable video; warning rectangles do not overlap at 96/144 DPI; text is
not clipped; no callback/ring/WASAPI/video hot-path change.
