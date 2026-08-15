# Non-blocking Capture-Audio Compatibility Warning Design

## Goal

The settings dialog must not prevent a user from starting either Video + Audio
or Audio Only solely because the selected capture input has no currently
supported 48 kHz uncompressed media type. It must instead state that playback
may fail or may not produce usable audio. The runtime remains responsible for
reporting an actual graph-connection failure.

## Behaviour

- The Start button stays enabled after an unavailable capture-audio probe in
  both run modes. Video + Audio still disables Start when no video capability is
  available, because that mode cannot run without video.
- A successful probe keeps the existing direct/compatible format message.
- An unavailable probe produces a localized warning containing the detected
  reason and a concise statement that the application will still try to start,
  but audio may fail or be unusable.
- The existing capture-audio `?` help continues to describe the 48 kHz direct
  recommendation, compatible formats, and the deferred 44.1 kHz resampling
  support.
- If the graph cannot connect at runtime, the existing error dialog remains the
  authoritative failure report and points to the recommended input formats.

## Status readability

- The status is explicitly split into a short headline and a second detail
  line. It uses a normal multiline static control instead of single-line
  clipping.
- In Audio Only mode, where video controls are hidden, the status gets a
  420-by-44 DIP region directly below the capture-audio selector. This makes
  the warning visible without the large blank gap shown in the report.
- In Video + Audio mode, the existing video capability status remains at its
  video-specific position; capture-audio selection continues to use its own
  compact status. The compatibility warning is shown in the existing
  video-capability status region as two lines only when audio is unavailable.
- No hover-only information is required: the complete warning is visible after
  wrapping, including at 96 and 144 DPI.

## Latency boundary

This is settings-window UI work only. It does not alter the capture callback,
the single application PCM ring, format conversion, WASAPI buffering, or any
video capture/render path.

## Tests and acceptance

- Policy tests cover the status rectangle at 96/144 DPI and verify it does not
  overlap the capture-audio row or the next visible control.
- Policy tests cover Start eligibility: audio unavailability never blocks
  Audio Only and does not add a new block to Video + Audio; unavailable video
  still blocks Video + Audio.
- Release build, CTest, and review confirm no real-time audio or video source
  changes.
