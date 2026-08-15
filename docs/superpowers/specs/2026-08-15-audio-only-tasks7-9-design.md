# Audio-Only Monitor Tasks 7-9 Design

## 1. Scope and governing rule

This document replaces only the remaining Tasks 7-9 portion of
`2026-08-15-audio-only-monitor-design.md`. Tasks 1-6 remain complete. There is
no Task 10.

The governing rule is **minimum audio latency**. A UI, diagnostic, spectrum,
or logging feature is acceptable only when it preserves the existing direct
playback topology:

```text
DirectShow PCM callback
-> the single PcmRingBuffer
-> optional existing DriftResampler
-> existing WasapiRenderer buffer
-> Windows audio endpoint
```

The remaining work must not add another playback queue, a whole-packet PCM
copy, another playback thread, an input resampler, or an automatic buffer
increase. The capture callback must contain no wait, mutex, allocation, file
I/O, FFT, formatting, or unbounded retry. The WASAPI packet loop must contain
no file I/O, FFT, allocation, or new wait. Diagnostic data is lossy: when it
cannot be published immediately, it is discarded instead of delaying audio.

## 2. Decisions that correct the original documents

- The work ends at Task 9. No new Task 10 is created.
- Channel mapping and gain remain in the existing WASAPI `temp` buffer. They
  are not moved into `AudioCaptureCallback` or the ring-buffer producer.
- The UI resets latency statistics through `AudioLatencyStats::RequestReset`.
  Only the WASAPI writer thread mutates accumulator state.
- `SpectrumSampleTap` remains the reviewed fixed atomic, lossy diagnostic tap;
  no second PCM ring or blocking SPSC queue is introduced.
- Hardware measurement is performed by the user. Codex supplies the procedure
  and result template, then analyzes logs supplied by the user. Missing
  measurements are recorded as `사용자 측정 대기`; no value is inferred.
- The previously reviewed stale `activeCaptureDeviceName` in separate-audio
  mode is cleared as part of Task 7 and covered by a pure policy test where
  practical.

## 3. Task 7: mixer, help, diagnostics, and UI-only smoke mode

### Mixer surface

Audio-only mode uses a modeless, minimizable window. It contains:

- capture-audio and output endpoint names;
- connection status;
- master, left, and right sliders from 0% through 200%;
- mute and Stereo, Mono, Left to Both, Right to Both, Swap controls;
- left/right peak meters and clipping status;
- exactly 24 frequency-spectrum bars;
- `Tab` diagnostics toggle;
- latency-statistics reset, settings, help, and exit commands.

The window is shown by default and continues playback when minimized. There
is no system-tray feature. At 100% DPI all controls fit without scrolling, and
the window follows the application's per-monitor DPI behavior.

### Help

First entry into audio-only mode shows versioned help. It states that removing
preview does not guarantee lower audio latency, the displayed latency excludes
capture-card/ADC/DAC/speaker delay, 10 ms may underrun, Shared versus Exclusive
depends on the endpoint, and gain above 100% can clip. The user can suppress
the current help version and reopen help from settings or the mixer.

### Spectrum and meters

The UI owns FFT and paint work. A 50 ms timer calls `TakeLatest`, performs the
fixed FFT, smooths display values, and invalidates only the meter/spectrum
region. Minimizing the window disables the spectrum tap and peak publication;
restoring reenables them.

Peak measurement is piggybacked onto the already available WASAPI `temp`
samples. It is enabled only while the mixer is visible and not minimized. It
uses fixed arithmetic and relaxed atomic publication, creates no second sample
pass when the channel-mixing loop is already active, and never changes PCM.
When the default fast path otherwise performs only the existing `memcpy`, an
enabled meter may scan the existing packet once for display peaks; this is CPU
observation work, not an added queue or copy. Minimization removes that scan.

### Diagnostics

`Tab` expands an `앱 내부 추정 지연` panel containing input format, capture
packet and callback interval, ring/resampler frames, WASAPI buffer and padding,
current/minimum/maximum/all-time/recent-10-second estimated latency, elapsed
time, underrun/overrun/late-packet counts, drift ppm, gains, peaks, and clipped
frames. It must never use an end-to-end latency label.

Reset calls `RequestReset(GetTickCount64(), 2000)`. The timer reads published
atomics and formats text on the UI thread only.

### UI-only smoke mode

`--audio-mixer-smoke-test` opens the mixer with synthetic, non-hardware state,
cycles representative diagnostic values, and exits after ten seconds. Its log
must show no video graph, Media Foundation decoder, D3D11 device, swapchain,
`VideoProcessorBlt`, or `Present` initialization.

## 4. Task 8: application composition

### Settings

The shared settings window adds a two-option execution-mode control. Audio-only
selection disables or hides video-only controls without modifying stored video
values. Capture device, separate capture-audio input, output endpoint, Shared/
Exclusive, WASAPI buffer, drift correction, PCM target, logging, language, and
help remain available.

Before Start is enabled, the selected effective audio input is probed for exact
48 kHz, 16-bit, stereo legacy or extensible PCM using the same predicate as
`PcmAudioBranch`. Failure names the input and required format. No 44.1 kHz input
resampler is added.

### Ownership and dispatch

`ApplicationState` owns the single ring, mix controls, spectrum tap, meter
state, latency statistics, counters, and stop event. These owners are created
before capture/WASAPI threads and destroyed only after both are joined.

`VideoAndAudio` retains its current viewer and `RunCaptureGraph` path.
`AudioOnly` creates the mixer and dispatches `RunAudioOnlyCapture`; it never
creates the video host, video grabber, decoder, D3D11 device, swapchain, or
preview window.

Audio-only startup order is:

```text
load settings and initialize owned state
-> show versioned help when required
-> create mixer window
-> start WasapiRenderer
-> start RunAudioOnlyCapture thread
-> run the UI message loop
```

Shutdown or settings reopen is:

```text
signal the audio-only graph stop event
-> capture thread detaches callback and releases graph objects
-> join capture thread
-> stop and join WasapiRenderer
-> destroy mixer resources
-> close Logger
```

This order prevents callbacks from reaching destroyed state. Capture failure
shows an audio-specific error and offers return to settings without mentioning
video formats.

### Live controls and logging

Mixer changes update `AudioMixControls` and the matching persisted
`AppSettings`; they do not restart the graph or endpoint. Device, output mode,
and buffer changes reopen settings and restart the relevant path.

The common `Diagnostics/SaveLog` setting governs both modes. A non-real-time
UI/application timer writes at most one summary every ten seconds and one final
summary during orderly shutdown. Real-time code updates counters only. Logger
failure disables saved logging without changing playback.

## 5. Task 9: documentation, audit, user-run hardware verification, and final review

Task 9 updates Korean and English user documentation, build information,
design notes, release notes, and `docs/audio-only-latency-results.md`. The
proposed release document is `docs/release-notes-v1.2.0.md` because selectable
audio-only monitoring is a new user-facing feature; the filename remains part
of the user's review of this design before implementation.

Codex performs:

- a clean Release configure/build and all CTests;
- a source-based hot-path audit against the pre-feature commit;
- a bounded-log automated and manual-software check that requires no capture
  hardware;
- an independent whole-feature code review and one scoped fix/re-review cycle
  if findings exist;
- preparation of exact user commands, a ten-minute-per-row checklist, log
  locations, and a result table.

The user performs the hardware matrix for GC515 USB audio and optional GC515
3.5 mm to Line In, Shared/Exclusive, 10 ms with 15/20 ms fallback, video+audio
MJPEG comparison, minimization, endpoint changes, and concurrent PC audio.
The user returns the generated logs and subjective notes. Codex analyzes those
artifacts later and updates the result document in a separate user-authorized
step.

Task 9 may finish before those artifacts exist, but documentation must say
`사용자 측정 대기`. It must not say hardware latency is verified and must not
publish inferred numerical results.

## 6. Sequential review gates

Tasks execute strictly in order: 7, then 8, then 9. Each task has its own
implementation commit(s), Release build, focused CTests, `git diff --check`,
independent task review, and fix/re-review loop. A task with an unresolved
Critical or Important finding does not advance. Task 9 ends with a cumulative
Tasks 1-9 review centered on the minimum-latency invariants.

## 7. Acceptance criteria

- Audio-only playback runs without constructing video or D3D resources.
- There remains exactly one playback PCM ring and no added packet queue, whole
  PCM copy, playback thread, callback wait, allocation, file write, or FFT.
- Mixer changes apply live in the existing WASAPI destination buffer.
- Spectrum, peaks, diagnostics, and logs can be disabled/minimized without
  affecting audio consumption.
- Both execution modes use bounded optional logs and preserve prior settings.
- Release x64 and all CTests pass after every task.
- Hardware results are either supplied by the user or explicitly marked
  pending; no unmeasured latency claim is made.
