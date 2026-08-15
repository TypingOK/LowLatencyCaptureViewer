# Audio Phase 1 Real-Time Safety Audit

Audit base: `0df31b5`
Audit implementation: current working tree after the final remediation pass

## Playback topology

- Playback `PcmRingBuffer` owner: `src/app/ApplicationState.h` (`ApplicationState::ring`). There is one application playback ring.
- Producer: `src/capture/AudioCaptureCallback.cpp` calls `ring_.Push` once after optional spectrum observation.
- Consumers: `src/audio/WasapiRenderer.cpp` calls exactly one of `PcmRingBuffer::Pop` or `DriftResampler::Render` for each writable WASAPI packet.
- Output copy: `WasapiRenderer.cpp` retains one `memcpy` from the endpoint-initialized `temp` buffer to the WASAPI buffer. Mixer processing mutates `temp` in place and adds no PCM packet copy or queue.

## Real-time bodies

- `AudioCaptureCallback::SampleCB` has no Logger call, `WaitFor*`, FFT call, `std::vector`, allocation expression, or mutex acquisition. Spectrum observation is a lossy fixed atomic sample store; ring push remains unconditional.
- The normal `WasapiRenderer` event wake remains `WaitForMultipleObjects(..., 100)`. `temp` is allocated once after endpoint buffer creation, before the render loop. The loop adds one atomic mixer snapshot, fixed arithmetic and a relaxed clipped-frame increment only when a non-default channel control is active.
- `CalculateSpectrumBars` is only defined in `SpectrumAnalyzer.cpp`; neither callback nor WASAPI renderer calls it. It uses fixed 1024-element arrays and executes on the future UI diagnostic consumer.
- Logger calls remain initialization/error-path behavior. No Logger call is introduced in the callback, ring, drift resampler, or render packet body.

## Video and audio-only boundary

- `AudioOnlyCaptureGraph.cpp` creates only DirectShow audio filter graph components and `PcmAudioBranch`; it has no video pin, video callback, decoder, D3D11, DXGI, Media Foundation decoder, swapchain, preview or HWND dependency.
- `AudioOnlyCaptureLinkTests` compiles and links the audio-only graph, PCM branch, DirectShow helpers, PCM ring, spectrum tap and diagnostics logger without video/D3D implementation sources or graphics libraries.
- Audio-only cleanup calls graph stop, branch callback detachment/reset, `CaptureGraph::Reset`, source releases, then `CoUninitialize`.

## Diagnostics and ownership

- `ApplicationState` owns `AudioMixControls`, `audioClippedFrames` and `AudioLatencyStats`; `AudioRuntimeContext` passes required references to WASAPI.
- WASAPI resets latency statistics after successful `IAudioClient::Start`, including endpoint reopen. The stats writer is the render thread; UI reads atomically published snapshots and submits resets as requests.
- Spectrum tap samples are independent of playback PCM. Each slot carries a writing/committed sequence stamp, so the UI discards a concurrently overwritten visualization window rather than waiting.
- Both combined and audio-only graphs stop best-effort, detach callbacks, destroy graph-owned filter references, destroy the graph, and only then release callback objects and their referenced state.
- Logger pruning accepts only timestamped `LowLatencyCapture_YYYYMMDD_HHMMSS(_partNN).log` names, so unrelated log files are excluded.

## Automated verification

Fresh Release build and CTest against `build-refactor` completed after the final remediation pass:

```text
13/13 tests passed
SettingsRoundTripTests, LoggerTests, DeviceEnumeratorTests, AudioBufferTests,
AudioMixerTests, SpectrumAnalyzerTests, AudioLatencyStatsTests,
CaptureModePolicyTests, AudioOnlyCaptureLinkTests, LatestVideoFrameTests,
WindowSizingTests, OutputLayoutTests, ApplicationTests
```

Hardware latency measurement remains a later user-operated Task 9 activity; this audit makes no end-to-end latency claim.
