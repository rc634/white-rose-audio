# White Rose Tape

A tape echo / looper as an audio effect for Logic and other DAWs: a plugin
(VST3 on Mac, Windows and Linux, and AU on a Mac), drawn in pixel art.

![panel](panel.png)

## The panel

Each tape has a window with its reels (they turn at the tape's speed - a
short TIME spins them fast - and wobble with AGE; old tape browns and spots)
and nine knobs:

- **TIME** (20 ms .. 2 s): the gap between the record head and the play head -
  really the motor's speed. Turning it while echoes are on the tape bends them
  in pitch, like a real tape machine speeding up or slowing down.
- **FEEDBACK** (0 .. 110%): how much of what comes off the tape goes back onto
  it. Around 50% a few repeats; 90% a long trail; 100% a loop that fades very
  slowly; past 100% (the ring turns pink) it holds and sings - the record
  path's compression and saturation keep it from running away.
- **AGE**: how much the motor wobbles - a slow wow, a quick flutter and a
  wandering drift. 25% is a faint, warm unsteadiness (about +-3 cents); 100% is
  seasick (about +-26 cents).
- **WET**: the echoes. **DRY**: your signal, straight through.
- **XTALK** (crosstalk, stereo only): a share of what comes off this tape is
  recorded onto the other one, so echoes cross from side to side.
- **DUCK**: the echoes step back while you play and swell up in the gaps. It
  listens to the input: from about -36 dBFS it pulls the echoes down - up to
  24 dB at full DUCK - and lets go within a few tenths of a second when you
  stop. A violet lamp by the knob lights while it ducks.
- **LOW CUT** (20 Hz = off .. 2 kHz) and **HIGH CUT** (800 Hz .. 20 kHz = off):
  12 dB/octave filters on the echoes you hear (not on what goes back onto the
  tape - the tape's own losses already darken each pass). Thin the repeats out
  of a bass's way, or turn them into a dark, distant smear.

On top: **LINK** (stereo only; turning it on copies tape A onto B, then
either tape's knobs move both), the size (2X/3X/4X, the sizes that fit your
screen), and the display, which shows what is under the mouse.

**Mono or stereo** is decided by the track: on a mono track there is one tape
(the second deck is covered); on a stereo track, two - tape A on the left, tape
B on the right. A mono input on a stereo track feeds both tapes, so two
different TIMEs (the defaults are 420 and 315 ms) spread a mono guitar wide.

Double-click a knob for its default; Shift-drag for fine moves; the scroll
wheel works too.

## Build it

From this folder (CMake 3.22 or newer and a C++17 compiler):

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
```

The first configure downloads JUCE. The plugins land in
`build/WhiteRoseTape_artefacts/Release/` (`VST3/`, and `AU/` on a Mac).

- **Windows:** copy `White Rose Tape.vst3` into `C:\Program Files\Common Files\VST3\`
  (or configure with `-DWRA_COPY_PLUGINS=ON` from an admin prompt to have the build do it).
- **Linux:** the VST3 is copied into `~/.vst3/`. Install JUCE's build
  dependencies first; see the [top-level README](../README.md#building-from-source).
- **Mac:** the plugins are copied into `~/Library/Audio/Plug-Ins/`
  (Components for the AU, VST3) when the build finishes. In Logic: quit and
  reopen it, then on an audio track's effect slot:
  **Audio Units -> White Rose Audio -> White Rose Tape**. If it does not show up:

```sh
auval -v aufx Ttap Tokk                     # should end with "AU VALIDATION SUCCEEDED"
killall -9 AudioComponentRegistrar
```

then Logic: Settings -> Plug-in Manager -> Reset & Rescan Selection.

## How it works

```
in ──┬──────────────────────────────────────────────────── DRY ──┐
     └─► (+) ─► squash ─► saturate ─► tape ─► low/high cut, duck ┴─ WET ─► out
          ▲                  ...the play head │
          ├──── FEEDBACK ────────────────────┤
          └──── the other tape's XTALK        (stereo)
```

Each tape is a ring buffer (2 s, a power of two long, so wrapping is a bit
mask). The record head writes at one end; the play head reads TIME behind it.

- **The motor**: TIME does not jump - the read position glides to the new
  delay (about a quarter of a second), and reading a delay that is changing is
  exactly what playing tape at a changing speed does: the pitch bends (turn
  400 ms down to 200 ms and the echo plays ~80% sharp for a moment).
- **AGE** adds to that delay a slow sine (wow, 0.6 Hz), a fast one (flutter,
  7 Hz) and smoothed random steps (drift). The read is 4-point Hermite
  interpolated, so even a sliding read stays clean.
- **The record path**: input + FEEDBACK x what comes off the tape (+ the other
  tape's crosstalk) -> a gentle compressor (2:1 above about -14 dBFS, 5 ms
  attack, 180 ms release) -> a soft, slightly lopsided tanh (tape saturation:
  warm even harmonics) -> the tape's losses (the top above ~6.5 kHz and the
  bottom below ~70 Hz) -> onto the tape. So every repeat is a little darker
  and thicker than the last, and high feedback saturates instead of exploding.
- **Cost**: per sample and per tape one interpolated read, one write, a few
  one-pole filters, two biquads and a tanh - both tapes with everything up use
  about 1% of one core. No latency.

Measured (`build/tape_test measure`): echoes land exactly on TIME; at 60%
feedback each repeat is ~5.7 dB quieter; at 100% the loop fades ~10 dB in 8 s;
at 110% it holds at about -10 dBFS indefinitely; crosstalk 30% puts the right
tape ~11 dB under the left; DUCK at full pulls the echoes 24 dB down while you
play and gives them back fully in the gap; LOW CUT at 300 Hz takes a 100 Hz
echo down 19 dB, HIGH CUT at 2 kHz an 8 kHz one 26 dB.

**Clean for hours.** The record head's position is kept inside the loop, so
the read position stays exact however long it runs (an earlier version let a
counter grow without end; after ~6 minutes its rounding made the echoes gritty
and bitcrushed). Checked: a 440 Hz tone through the tape for 12 minutes stays
as smooth at the end as at the start. And the output has a soft safety:
untouched below -2 dBFS, then a tanh knee - dry and echoes together cannot clip.

## Files

```
source/dsp/TapeEngine.h    the tapes: plain C++17, no JUCE (the knobs' list is here too)
source/PluginProcessor.*   the plugin: parameters, mono/stereo, saving
source/PluginEditor.*      the panel, drawn pixel by pixel into a 400x268 image
source/ui/PixelData.h      the game's palette and pixel fonts (made by basalt/tools/art)
tools/tape_test.cpp        measure | render <dir>  (cmake --build build --target tape_test)
```

## Name

The maker is **White Rose Audio** and the plugin is **White Rose Tape** (it began as Tokki Tape). Its identity codes
(manufacturer `Tokk`, plugin `Ttap`) and its saved state's tag (`TokkiTape`) keep the old name, so projects saved before
the rename still open. If an old `Tokki Tape.component` or `Tokki Tape.vst3` is installed, delete it: two plugins with the
same codes confuse hosts.
