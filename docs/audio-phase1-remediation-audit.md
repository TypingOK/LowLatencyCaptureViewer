# Audio Phase 1 real-time safety audit

Audit base: `0df31b5`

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
- The test suite currently contains 14 registered Release tests. The verification
  gate is `tools/verify-refactor.ps1 -SkipConfigure`, followed by CTest with
  `--output-on-failure`.

The source audit establishes that the feature adds no queue, blocking wait, file
I/O, FFT, or unbounded retry to the audio callback, and no extra playback PCM
copy. It deliberately makes no numeric end-to-end latency claim.
