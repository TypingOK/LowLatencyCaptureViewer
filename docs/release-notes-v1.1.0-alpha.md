# Release notes v1.1.0-alpha

## Selectable audio-only monitoring

- One executable now offers **Video + Audio** and **Audio Only** modes.
- Audio Only creates a compact mixer instead of a preview window and does not
  construct the video pin, compressed decoder, D3D11 renderer, or swapchain.
- The resizable Light/Dark mixer provides exact master/left/right 0-200% gain,
  mute, channel mapping, numeric instantaneous stereo dBFS peaks, clipping
  status, and Tab diagnostics.
- Settings always shows its full layout. A compact `?` beside execution mode
  explains both modes without changing first-run-help state.
- Input preflight accepts 48 kHz mono/stereo 16/24/32-bit PCM and 32-bit float.
  16-bit stereo PCM remains the conversion-free recommendation. No hidden 44.1
  kHz input resampler has been added.
- Optional bounded logs are shared by both modes and use timestamped filenames.

Removing the video preview does not guarantee lower audio latency. The displayed
value is an app-internal estimate and excludes capture hardware, ADC, DAC,
speaker, and acoustic delay.

## Latency architecture

The playback path remains DirectShow callback -> the single `PcmRingBuffer` ->
optional existing drift resampler -> existing WASAPI render buffer. The former
spectrum tap and FFT path were removed completely. dBFS conversion, text
formatting, and saved-log writes remain outside the real-time callback and
WASAPI packet paths. Hardware verification remains **사용자 측정 대기**.
