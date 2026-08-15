# Audio Phase 1 real-time safety audit

Audit base: `0df31b5`; selectable audio-only comparison head: `bed6216`.

This is a source-level audit. It does not claim hardware latency results; those
require the user-operated measurement planned for Task 9.

## Playback topology and steady-state cost

- There is one application playback `PcmRingBuffer`, owned by
  `ApplicationState::ring` (`src/app/ApplicationState.h`).
- The capture producer performs one unconditional `ring_.Push` per accepted PCM
  sample (`src/capture/AudioCaptureCallback.cpp:50`). Spectrum observation is a
  lossy side tap before that push; a failed atomic publication drops diagnostics
  instead of retrying.
- The WASAPI consumer uses `PcmRingBuffer::Pop` directly, or the existing
  `DriftResampler::Render` path (`src/audio/PcmRingBuffer.cpp:65`,
  `src/audio/DriftResampler.cpp:42`). No second PCM queue or full-packet copy was
  introduced.
- The render wait is still endpoint-event driven with a 100 ms maintenance
  timeout (`src/audio/WasapiRenderer.cpp:275`). The timeout detects endpoint
  changes; it is not an added packet delay because the audio event wakes the wait
  immediately.
- FFT work remains outside both real-time paths. `CalculateSpectrumBars` is only
  implemented in `src/audio/SpectrumAnalyzer.cpp:63` and is not called by the
  capture callback or WASAPI renderer.

## Audio-only graph and lifetime

- `src/capture/AudioOnlyCaptureGraph.cpp` builds the DirectShow audio path only;
  it has no video pin, D3D11, DXGI, decoder, swapchain, preview, or HWND
  dependency.
- `PcmAudioBranch` accepts an exact enumerated 48 kHz, 16-bit, stereo legacy PCM
  or `WAVE_FORMAT_EXTENSIBLE` PCM type and passes that same type to
  `SetMediaType` and source `ConnectDirect`
  (`src/capture/PcmAudioBranch.cpp:31-48`). Intelligent Connect is not used.
- Reset order is callback detach, graph-reference release, then callback release
  (`src/capture/PcmAudioBranch.cpp:50-53`). `Reset` is idempotent and the
  destructor calls it.

## Diagnostics and logging boundaries

- Latency reset requests use a fixed in-object mailbox; no reset-node allocation
  occurs. Snapshot publication is rate-limited while the per-packet check uses
  cheap atomic loads (`src/audio/AudioLatencyStats.cpp`).
- Saved-log formatting, allocation, rotation, pruning, writes, and flushes occur
  only through `Logger`; no logger call exists in the capture callback, PCM ring,
  drift resampler, or WASAPI packet body.
- Managed-file pruning is restricted to
  `LowLatencyCapture_YYYYMMDD_HHMMSS(_partNN).log`
  (`src/diagnostics/Logger.cpp:34-42,181`). Unrelated files are excluded.
- `LoggerTests` covers disabled logging, concurrent `Open`, multiple sessions,
  rotation size/count/total limits, oversized records, `maxFiles=0`, age pruning,
  an obstructed log directory, null HRESULT context, and managed-name filtering
  (`tests/LoggerTests.cpp:115-233`). OS-level post-open disk-full/write/flush
  failure injection is not automated; production code disables only the saved
  sink on those failures and leaves the caller's output path running.

## Automated coverage and limits

- Fresh/empty INI defaults and full settings round-trip are checked in
  `SettingsRoundTripTests` (`tests/SettingsRoundTrip.cpp:119-162`).
- Latency reset publication is exercised with reset writers concurrent with the
  snapshot reader, while a request/acknowledgement handshake guarantees every
  reset is consumed by `Observe` (`tests/AudioLatencyStatsTests.cpp:38-87`).
- PCM format tests cover legacy PCM, valid extensible PCM, float subtype,
  undersized extensible metadata, a real six-channel layout, wrong rate and wrong
  channel count (`tests/PcmAudioBranchTests.cpp:14-22`). A real COM graph test
  exercises partial construction failure plus repeated cleanup
  (`tests/PcmAudioBranchTests.cpp:23-39`). It does not inject every individual COM
  call failure or race an in-flight hardware callback; those remain hardware or
  fault-injection test gaps and are not claimed as covered.
- The test suite currently contains 16 registered Release tests. The verification
  gate is `tools/verify-refactor.ps1 -SkipConfigure`, followed by CTest with
  `--output-on-failure`.

The source audit establishes that the feature adds no queue, blocking wait, file
I/O, FFT, or unbounded retry to the audio callback, and no extra playback PCM
copy. It deliberately makes no numeric end-to-end latency claim.

## Tasks 7-9 cumulative hot-path audit

- Single ring ownership remains `ApplicationState::ring`
  (`src/app/ApplicationState.h:106`). Accepted PCM still calls exactly one
  `ring_.Push` (`src/capture/AudioCaptureCallback.cpp:50`). Consumption is the
  existing direct `ring.Pop` (`src/audio/WasapiRenderer.cpp:350`) or the existing
  drift-resampler `ring_.Pop` (`src/audio/DriftResampler.cpp:36`).
- The callback has no wait, mutex, allocation, file write, FFT, formatting, or
  retry in `SampleCB`; its factory allocation occurs outside callbacks
  (`src/capture/AudioCaptureCallback.cpp:62`). The spectrum side tap uses fixed,
  lossy atomics before the unconditional ring push.
- The WASAPI packet loop retains its endpoint-event wait and maintenance timeout
  (`src/audio/WasapiRenderer.cpp:276`). Its `temp` vector is allocated once per
  endpoint before the loop (`:254`); the packet path adds no allocation or log.
  It retains one destination `memcpy` (`:398`) and no additional PCM queue.
- Mixer FFT and formatting are on the 50 ms UI timer. Audio-only summaries are
  gated by `ShouldWriteAudioSummary` and run on the application thread at first
  observation, no more than once per ten seconds, plus final shutdown
  (`src/app/Application.cpp:133,173`; `src/app/ApplicationPolicy.cpp:9`).
- AudioOnly dispatch returns before viewer class/window creation and calls only
  `CreateAudioMixerWindow` and `RunAudioOnlyCapture`
  (`src/app/Application.cpp:164,168,272`). Its capture source list has a CMake
  configure guard against VideoCaptureCallback, CompressedDecoder, and
  D3D11Renderer.
- The audio-only graph waits only on its owned stop event after `Run`, then
  detaches the callback, releases branch/graph references, releases the callback,
  and calls `CoUninitialize` (`src/capture/AudioOnlyCaptureGraph.cpp:111-128`).
  Production shutdown uses the tested signal/join/stop policy before mixer and
  logger destruction (`src/app/Application.cpp:175-183`).
- Video mode continues through `RunCaptureGraph` (`src/app/Application.cpp:395`).
  Normal rendering retains one upload and one `VideoProcessorBlt` followed by one
  real `Present` (`src/video/D3D11Renderer.cpp:733,694,704`); the occlusion probe
  remains `Present(...DXGI_PRESENT_TEST)` and is not a displayed-frame Present.
- Logger retention is 2 MiB per part, five managed files, 10 MiB total, and seven
  days (`src/diagnostics/Logger.h:12-15`). Pruning accepts only the exact managed
  filename grammar (`src/diagnostics/Logger.cpp:34-42,181`) and excludes unrelated
  files, smoke logs, raw PCM, frames, and FFT arrays.

These are source proofs, not hardware measurements. The five-row GC515/Line In
matrix remains `사용자 측정 대기` in `docs/audio-only-latency-results.md`.
