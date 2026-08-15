# Refactor Baseline v1.0.6.2

## Measurement setup

- Commit: `ce23140a7dec5c8f57d427afd73e46bd5be65515` (before implementation)
- Capture device:
- Audio capture source:
- Output device and Shared/Exclusive mode:
- Resolution / pixel format / requested FPS / negotiated FPS:
- Presentation mode and monitor refresh rate:
- Drift correction and PCM target:

## Before modularization

| Run | Duration | Captured | Presented | Replaced | App latency latest/observed range | Audio underrun | Audio overrun |
| --- | ---: | ---: | ---: | ---: | --- | ---: | ---: |
| 1 | 10 s | | | | | | |
| 2 | 10 s | | | | | | |
| 3 | 10 s | | | | | | |

Record values from the Tab OSD after its two-second warm-up. Use the same
capture-device mode, monitor, presentation setting, output mode, drift setting,
and PCM target for every run. Do not change settings between runs.

## Hardware-baseline status

Hardware baseline pending: this development environment has no accessible
capture device or measurement session. Fill the table on the target PC before
claiming latency verification for the refactor.

## After modularization

| Run | Duration | Captured | Presented | Replaced | App latency latest/observed range | Audio underrun | Audio overrun |
| --- | ---: | ---: | ---: | ---: | --- | ---: | ---: |
| 1 | 10 s | | | | | | |
| 2 | 10 s | | | | | | |
| 3 | 10 s | | | | | | |

Complete this section only after every modularization task is finished. Compare
it directly against the matching pre-refactor runs; do not add buffering to
hide a regression.
