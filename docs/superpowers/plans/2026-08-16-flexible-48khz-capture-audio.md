# Flexible 48 kHz Capture Audio Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Support common 48 kHz PCM and float capture inputs without changing the direct lowest-latency path or adding a PCM queue.

**Architecture:** Shared capture-format policy describes and validates the selected DirectShow media type. The existing ring gains an in-place compatible conversion writer, while direct 16-bit stereo continues through `Push`. Preflight and graph setup share one selector; the settings UI shows a compatible/direct status and a focused format-help button.

**Tech Stack:** C++20, Win32 UI, DirectShow `AM_MEDIA_TYPE`/`WAVEFORMATEX`, existing CMake/CTest.

## Global Constraints

- Support only 48 kHz, one/two-channel signed 16/24/32-bit PCM and 32-bit float.
- Do not implement 44.1 kHz resampling or compressed audio support.
- Keep one playback ring, one capture callback, and the existing WASAPI topology.
- Direct 48 kHz / 16-bit / stereo PCM must still call `PcmRingBuffer::Push`.
- Compatible conversion cannot allocate, wait, log, create a queue/thread, or make a whole-packet PCM copy.

---

### Task 1: Shared compatible-format policy

**Files:**
- Create: `src/audio/CaptureAudioFormat.h`, `src/audio/CaptureAudioFormat.cpp`
- Modify: `src/capture/PcmAudioBranch.h/.cpp`, `src/capture/AudioOnlyCaptureGraph.h/.cpp`
- Test: `tests/CaptureAudioFormatTests.cpp`, `CMakeLists.txt`

**Interfaces:**
- Produces `CaptureAudioFormat`, `ClassifyCaptureAudioMediaType`, and
  `SelectSupportedCaptureAudioMediaType(IPin&)`.

- [ ] **Step 1: Write failing format tests**

```cpp
REQUIRE(ClassifyCaptureAudioMediaType(MakePcm(48000, 24, 2)).supported);
REQUIRE(ClassifyCaptureAudioMediaType(MakeFloat(48000, 32, 1)).compatible);
REQUIRE(!ClassifyCaptureAudioMediaType(MakePcm(44100, 16, 2)).supported);
```

- [ ] **Step 2: Run the target and confirm it fails because the format API is absent.**
- [ ] **Step 3: Implement strict legacy/extensible validation and descriptor formatting.**
- [ ] **Step 4: Run `CaptureAudioFormatTests` and confirm it passes.**
- [ ] **Step 5: Commit `feat: classify compatible 48khz capture audio`.**

### Task 2: Direct in-ring compatible conversion

**Files:**
- Modify: `src/audio/PcmRingBuffer.h/.cpp`, `src/capture/AudioCaptureCallback.h/.cpp`
- Test: `tests/AudioBufferTests.cpp`, `CMakeLists.txt`

**Interfaces:**
- Consumes `CaptureAudioFormat`.
- Produces `PcmRingBuffer::PushConverted(const BYTE*, size_t, const CaptureAudioFormat&, bool, uint64_t)`.

- [ ] **Step 1: Write failing conversion tests**

```cpp
ring.PushConverted(pcm24.data(), 2, pcm24Format, false, 0);
REQUIRE(PopFrames(ring) == ExpectedStereo16(...));
```

- [ ] **Step 2: Run `AudioBufferTests` and confirm the missing writer fails.**
- [ ] **Step 3: Implement per-frame 24/32-bit, float, and mono conversion under the existing ring lock.**
- [ ] **Step 4: Preserve `Push` for direct input and add callback selection tests.**
- [ ] **Step 5: Run focused Release tests and commit `feat: convert compatible 48khz capture audio in ring`.**

### Task 3: Probe/runtime media-type parity

**Files:**
- Modify: `src/capture/PcmAudioBranch.*`, `src/capture/AudioOnlyCaptureGraph.*`, `src/capture/AudioCaptureCallback.*`, `src/app/Application.cpp`
- Test: `tests/PcmAudioBranchTests.cpp`, `tests/AudioOnlyCaptureLinkTests.cpp`

**Interfaces:**
- Consumes the shared type selector and descriptor.
- Produces `ProbeCompatibleCaptureAudio` result with selected format/status.

- [ ] **Step 1: Add a failing parity test for a non-direct 48 kHz candidate.**
- [ ] **Step 2: Confirm it fails under exact-only selection.**
- [ ] **Step 3: Use the same selector for preflight and graph setup, pass descriptor to callback, and preserve direct `Push`.**
- [ ] **Step 4: Verify rejection of 44.1 kHz and malformed frame lengths.**
- [ ] **Step 5: Run Release capture boundary tests and commit `feat: connect compatible capture audio formats`.**

### Task 4: Format status and contextual help

**Files:**
- Create: `src/ui/CaptureAudioFormatHelp.h/.cpp`
- Modify: `src/ui/SettingsDialog.cpp`, `src/ui/SettingsDialogState.h`, `src/app/ApplicationPolicy.*`, `tests/ApplicationPolicyTests.cpp`, `README.md`, `README.ko.md`, `DESIGN.txt`, `docs/release-notes-v1.2.0.md`

**Interfaces:**
- Produces a 24 DIP capture-audio `?` button and text derived from the shared descriptor.

- [ ] **Step 1: Add failing policy tests for help rectangle non-overlap and direct/compatible/rejected status labels.**
- [ ] **Step 2: Confirm the policy target fails.**
- [ ] **Step 3: Add the button, help dialog, DPI layout, and exact status text; Start is enabled for supported compatible input.**
- [ ] **Step 4: Update English/Korean documentation with support and 44.1 kHz limitation.**
- [ ] **Step 5: Run focused UI tests and commit `feat: explain compatible capture audio formats`.**

### Task 5: Full verification and review

**Files:**
- Verify only.

- [ ] **Step 1: Configure a new Release build directory and build all targets.**
- [ ] **Step 2: Run full CTest and `git diff --check`.**
- [ ] **Step 3: Audit callback and ring sources for a single ring, direct Push, no new callback allocation/wait/I/O/queue, and unchanged WASAPI/video paths.**
- [ ] **Step 4: Request independent review focused on format parity, conversion correctness, callback lifetime, and latency invariants.**
