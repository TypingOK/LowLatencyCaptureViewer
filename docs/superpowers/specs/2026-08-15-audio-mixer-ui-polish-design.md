# Audio Mixer UI Polish Design

## 1. Scope and governing rule

This change fixes the audio-only mixer layout and visualization problems found
during the first GC515/Line In hardware run. It also closes the four remaining
differences found when the Tasks 1-9 implementation was compared with its
design documents.

The governing rule remains **minimum audio latency**. This work is restricted
to UI layout, presentation, settings persistence, non-real-time diagnostics,
and verification evidence. It must not add or alter any playback queue, PCM
copy, playback thread, resampler, WASAPI buffer, or callback synchronization.

The authoritative playback topology remains:

```text
DirectShow PCM callback
-> the single PcmRingBuffer
-> optional existing DriftResampler
-> existing WasapiRenderer buffer
-> Windows audio endpoint
```

The audio callback must still contain no wait, mutex, allocation, file I/O,
FFT, formatting, or retry. The WASAPI packet loop must still contain no new
wait, allocation, file I/O, or FFT.

## 2. Hardware-run evidence

The supplied first-run log shows Line In capture with a 20 ms DirectShow
packet, no underrun, no overrun, no late packet, no clipping, and app-internal
estimated latency spanning 22-42 ms with an average near 29.5 ms. These figures
do not include capture-card, ADC, DAC, speaker, or other end-to-end delay and
must not be presented as verified total latency.

The user reported that sound and rhythm-game interaction appeared correct.
The defects observed in the same run are UI defects: clipped device text,
overlapping right meter and clipping text, fixed window size, and spectrum
bars that were not visibly useful.

## 3. Resizable mixer layout

The mixer becomes a normal resizable overlapped window. It retains minimize,
close, settings, and exit behavior and adds a minimum tracking size that keeps
every visible control usable without overlap or scrolling.

The default client size is larger than the current 600 x 330 DIP collapsed
layout. The exact default and minimum sizes are centralized in the pure layout
policy rather than duplicated in the Win32 window procedure.

The layout uses these nonoverlapping regions:

1. master, left, and right gain rows;
2. mute, channel mode, diagnostics, reset, help, settings, theme, and exit
   commands;
3. connection state, input device, and output device on separate lines;
4. left/right peak meters with a dedicated clipping-status area;
5. the 24-bar spectrum, which receives the remaining expandable client area;
6. the diagnostics panel below the spectrum when expanded.

Horizontal growth primarily expands sliders, device-name fields, meters, and
spectrum width. Vertical growth primarily expands the spectrum and, when
visible, diagnostics. Long endpoint names are ellipsized inside their own
rows; they never overwrite adjacent status text. Resizing does not change
audio, settings, or diagnostic publication state.

`WM_GETMINMAXINFO` enforces the DPI-scaled minimum outer size. `WM_SIZE`
recalculates child rectangles from the actual client rectangle. `WM_DPICHANGED`
updates fonts, minimum metrics, and layout using the new monitor DPI while
honoring the suggested window rectangle.

Minimization continues playback but disables the spectrum tap and peak
publication exactly as before. Restore reenables them.

## 4. Gain controls and exact numeric entry

Master, left, and right gain each have:

- the existing 0-200 slider;
- an adjacent editable numeric value;
- a percent sign or percent-formatted presentation;
- immediate two-way synchronization between accepted numeric values and the
  slider.

The numeric edit accepts decimal integers only. Committed values are clamped
to 0-200. Up/Down changes by 1 percent and Page Up/Page Down changes by 10
percent. A typed value is committed on Enter or focus loss. Incomplete text is
not published to audio; invalid or empty text restores the last accepted
value.

Slider movement continues to publish through the existing
`AudioMixControls::Set` atomic snapshot. Numeric commit uses the same path.
Neither interaction restarts the DirectShow graph or WASAPI endpoint. The
matching `AppSettings` values remain persisted on orderly audio-only shutdown.

## 5. Light and dark themes

The mixer has a single immediate theme-toggle command. Its label describes the
available action (`밝게` while dark, `어둡게` while light). The selected theme
is persisted in `AppSettings` and the existing INI store and restored on the
next launch. Existing settings files without the key use the light theme,
matching the shared settings window.

Light mode uses system-like light surfaces and dark text. Dark mode uses a
dark surface with explicitly contrasting text, meter tracks, spectrum frame,
edit controls, combo box, buttons, and focus/selection states. Theme changes
recreate only UI brushes/colors and invalidate the mixer. They do not restart
or signal capture or playback components.

The first implementation is deliberately limited to the audio mixer. It does
not redesign the existing settings or video viewer windows.

## 6. Visible spectrum behavior

The existing 24 bars and UI-thread-only FFT remain authoritative. The display
mapping changes from direct normalized magnitude to a bounded display-only dB
mapping with a defined noise floor and ceiling. Silence remains zero-height;
ordinary Line In material becomes visibly useful without changing PCM or
claiming calibrated sound-pressure levels.

Attack and decay smoothing remain display-only. Nonzero visible bars receive
at least one physical pixel after DPI scaling. Bar width and height are derived
from the current spectrum rectangle. FFT, mapping, smoothing, and paint remain
on the UI thread. No spectrum operation is moved into the capture callback or
WASAPI packet loop.

## 7. Remaining design-difference corrections

### Settings help entry

The shared settings window adds an audio-only help command that is available
when AudioOnly is selected. It opens the same versioned help content as the
mixer. Opening help manually does not automatically suppress future first-run
help; suppression changes only when the user selects the existing
`다시 표시하지 않음` action.

### Live output endpoint name

The mixer displays endpoint-name changes while it is running. It must not lock
the renderer endpoint-name mutex every 50 ms. `WasapiRenderer` publishes a
non-real-time endpoint-name generation when the name changes. The UI timer
compares this generation and copies the endpoint name only after a change.
No audio packet processing depends on this diagnostic update.

### Complete UI smoke evidence

`--audio-mixer-smoke-test` explicitly records all of these as not created or
not called:

- capture graph;
- video pin;
- Media Foundation decoder;
- D3D11 device;
- swapchain;
- `VideoProcessorBlt`;
- `Present`.

The smoke path still runs before normal capture/viewer construction and exits
after approximately ten seconds.

### Fresh build verification

Final verification uses a newly named, previously nonexistent build directory
and performs configure, Release x64 build, and the complete Release CTest
suite. Reusing an earlier configured build directory does not satisfy this
specific evidence requirement.

## 8. Testing strategy

Implementation follows test-first changes to pure policies before Win32
wiring.

Automated coverage includes:

- minimum/default/client-size layout at 96 and 144 DPI;
- collapsed and expanded diagnostics layouts;
- no intersection among connection, meter, clip, spectrum, and diagnostics
  rectangles;
- growth of expandable regions when the client grows;
- numeric gain parsing, clamping, invalid-input restoration, and key steps;
- slider/numeric value synchronization policy;
- light/dark settings default, load, save, and malformed-value fallback;
- spectrum display mapping for silence, low nonzero input, and bounded maximum;
- endpoint-name generation change policy;
- the complete smoke-log absence marker set.

Final software verification consists of a fresh configure, Release x64 build,
all CTests, `git diff --check`, and the ten-second mixer smoke mode. The user
performs final visual and hardware confirmation for resizing, DPI, both themes,
long endpoint names, numeric editing, visible spectrum, minimization, and
uninterrupted audio.

## 9. Acceptance criteria

- The mixer is freely resizable above a DPI-scaled minimum and opens at a
  comfortably larger default size.
- Connection, endpoint names, meters, clipping, spectrum, and diagnostics do
  not overlap at the minimum size.
- Master/L/R values are visible and can be entered exactly from 0 through 200.
- Light and dark themes switch immediately and persist without restarting
  audio.
- All 24 spectrum bars are present and normal audio produces a visible display.
- Settings and mixer can both open the audio-only help.
- Runtime default-endpoint changes update the mixer name without polling a
  real-time lock on every UI tick.
- Smoke logs explicitly cover every forbidden video/MF/D3D initialization or
  call listed above.
- There remains exactly one playback PCM ring and no added PCM queue, whole
  packet copy, playback thread, input resampler, automatic buffer increase,
  callback wait/allocation/I/O/FFT, or WASAPI-loop allocation/I/O/FFT/new wait.
- Hardware latency remains user-measured; no end-to-end value is inferred from
  app-internal diagnostics.

## 10. Revision: simplified mixer and always-expanded settings

The first hardware UI run supersedes the spectrum and collapsible-settings
parts of this document as follows.

- Remove the spectrum feature completely: mixer bars, FFT/display mapping,
  `SpectrumSampleTap`, capture-callback observation, runtime wiring, and tests.
  This reduces rather than adds real-time work.
- Replace L/R painted peak bars with UI-thread numeric instantaneous peak
  values: `L -18.4 dBFS`, `R -20.1 dBFS`; zero is `-∞ dBFS`, values at or above
  -3 dBFS use a warning color, and clipping uses red. This consumes the existing
  WASAPI peak atomics and adds no RMS calculation or PCM pass.
- Remove the advanced-settings show/hide feature and its button. The settings
  window always uses the full layout. Video-only controls remain hidden in
  AudioOnly, while every audio setting remains visible.
- Replace the long audio-only help button with the same compact `?` convention
  used by other settings help. The button remains beside execution mode and
  explains both modes; manual help never changes first-run suppression state.
- Reduce mixer default/minimum height after spectrum removal while preserving
  resizing, Light/Dark, exact Master/L/R entry, diagnostics, and nonoverlap.

Acceptance additionally requires a single settings layout at 96/144 DPI,
mode/help/start/cancel nonintersection, no remaining advanced-toggle reference,
and no spectrum type/call/source in the production target.
