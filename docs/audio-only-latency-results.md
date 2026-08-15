# Audio-only hardware latency verification

Status: **사용자 측정 대기**. This document contains no inferred hardware result.

Removing the video preview does not guarantee lower audio latency. The displayed
value is an app-internal estimate and excludes capture hardware, ADC, DAC,
speaker, and acoustic delay.

## Test setup

Record before testing: capture device and driver version, USB port/controller,
Windows version, output endpoint and driver, speaker/headphone path, CPU/GPU,
console format, and application commit/version.

For Line In, connect `GC515 3.5 mm output -> sound-card Line In`, select that
DirectShow audio input, and disable Windows **Listen to this device** to avoid a
second delayed monitoring path.

## Procedure

1. Close OBS, vendor capture utilities, and other applications using the input.
2. Select the row's mode and a 10 ms PCM target. Start with drift correction Off.
3. Let playback warm up for two minutes, press **Tab**, then select **Reset stats**.
4. Run each row for at least ten minutes while also playing ordinary PC audio.
5. Record callback interval min/max/average, app-estimated latency
   min/max/average/recent, errors, CPU/GPU, subjective result, and log filename.
6. If underruns repeat, rerun that row at 15 ms and then 20 ms. Do not replace
   the 10 ms result; add the fallback result beside it.
7. Return the managed `LowLatencyCapture_YYYYMMDD_HHMMSS*.log` files and notes.
   Codex will analyze them only after the user supplies them.

Logs: `%LOCALAPPDATA%\LowLatencyCaptureViewer\logs`.

## Result matrix

| Input | Mode | Output | PCM target | Callback interval min/max/avg | App latency min/max/avg/recent | Underruns | Overruns | Late packets | Clipping | CPU/GPU | Subjective result | Log filename |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GC515 USB audio | Video+Audio MJPEG | Shared | 10 ms | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 |
| GC515 USB audio | AudioOnly | Shared | 10 ms | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 |
| GC515 USB audio | AudioOnly | Exclusive | 10 ms | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 |
| GC515 3.5 mm -> Line In | AudioOnly | Shared | 10 ms | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 |
| GC515 3.5 mm -> Line In | AudioOnly | Exclusive | 10 ms | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 | 사용자 측정 대기 |

## Interpretation boundary

Compare rows only after checking error counts and callback stability. A lower
app estimate does not prove lower HDMI-to-speaker latency. An external loopback
or acoustic measurement is required for an end-to-end numerical claim.
