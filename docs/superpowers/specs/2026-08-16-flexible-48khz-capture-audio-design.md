# Flexible 48 kHz Capture Audio Design

## Goal

Audio-only capture accepts common uncompressed 48 kHz inputs instead of
requiring only 16-bit stereo PCM. The existing 48 kHz / 16-bit / stereo PCM
path remains the conversion-free, lowest-latency recommendation. 44.1 kHz and
compressed audio remain unsupported in this change.

## Non-negotiable latency rules

- There is exactly one playback `PcmRingBuffer` in `ApplicationState`.
- The direct 48 kHz / 16-bit / stereo PCM callback remains `ring.Push(...)`.
- A compatible input is converted directly while writing that same ring; it
  creates no scratch PCM packet, additional queue, worker, allocation, file
  I/O, retry, or wait.
- The existing ring mutex is retained; no additional callback synchronization is
  introduced.
- The WASAPI renderer, its buffer size, its event wait, its resampler, and all
  video capture/Upload/Blt/Present paths are unchanged.

## Supported media types

The probe and runtime choose the same media type from the selected effective
audio pin. A supported type must be uncompressed audio at exactly 48,000 Hz,
with one or two channels, and be one of:

- signed PCM with 16, 24, or 32 valid bits;
- IEEE float with 32 bits.

Legacy `WAVEFORMATEX` and `WAVEFORMATEXTENSIBLE` are accepted. Extensible PCM
and float must expose their matching subtype; mono and stereo use the matching
standard speaker masks when a mask is present. Inputs with another sample rate,
more than two channels, malformed block alignment, unsupported bit depth, or
compressed subtypes are rejected. 44.1 kHz is explicitly rejected with the
reason that sample-rate conversion is planned for later work because it can add
latency and affect quality.

## Conversion path

`CaptureAudioFormat` describes the negotiated input: encoding, bits, channels,
block alignment, and whether it is the direct path. `PcmRingBuffer::PushConverted`
accepts that descriptor plus source bytes and writes internal signed 16-bit
stereo frames under its existing lock.

- Direct `16-bit PCM stereo`: `AudioCaptureCallback` keeps calling `Push`.
- Mono: convert one source sample and duplicate it to left and right.
- 24-bit PCM: sign-extend three bytes and reduce to signed 16-bit.
- 32-bit PCM: reduce signed 32-bit to signed 16-bit.
- 32-bit float: clamp to `[-1.0, 1.0]`, scale and saturate to signed 16-bit.

There is no RMS computation, sample-rate conversion, packet-wide temporary
buffer, or change to output timing. Existing packet/overrun accounting uses the
input frame count, which is also the internal frame count at 48 kHz.

## Capture graph and preflight parity

`PcmAudioBranch` enumerates candidate media types with the shared support and
descriptor helpers, selects the first supported type, configures the Sample
Grabber with exactly that type, and passes its descriptor to the callback.
`ProbeExactCapturePcm` is renamed to reflect compatible 48 kHz capture audio
and calls the same pin and media-type selection helpers. The status result
contains the selected descriptor and compatibility classification, ensuring the
settings dialog in both modes never enables Start for a type the runtime cannot
connect.

## Settings UI and help

The capture-audio row gains a 24 by 24 DIP `?` button. It is visible whenever
the capture-audio selector/status is visible and follows the same DPI layout.
Its modal help explains:

- direct 48 kHz / 16-bit / stereo PCM is recommended because no conversion is
  performed;
- 48 kHz 24/32-bit PCM, 32-bit float, and mono are supported through immediate
  in-ring conversion with no added queue or intentional delay, while adding a
  small CPU cost;
- 44.1 kHz is not yet supported because resampling can add latency and can
  reduce audio quality;
- unsupported or malformed inputs display an advisory warning; Start remains
  available so the user can try the runtime graph connection.

Audio-only status uses Korean/English localized strings to show either
`Direct · 48 kHz / 16-bit / stereo PCM (recommended)`, a compatible conversion
descriptor, or the precise rejection reason. Start is enabled for any selected
supported type.

## Tests and acceptance

Unit tests cover legacy/extensible type classification, direct classification,
24/32-bit signed conversion, float clamp and endpoints, mono duplication,
malformed frame rejection, and direct `Push` preservation. Boundary tests prove
the probe and branch use the same effective pin and media selector. UI policy
tests cover help layout/visibility and all status classification text. Release
build, CTest, and code review must verify no new PCM queue, packet copy,
callback allocation/I/O/wait, WASAPI topology change, or video hot-path change.
