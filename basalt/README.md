# BASALT

A valve bass amp. Mono. No latency. A plugin (VST3, and AU on a Mac) and a standalone app, for Mac, Windows and Linux.

![panel](panel.png)

Hear it: [Basalt - demo.mp3](<Basalt - demo.mp3>)

    in - INPUT (gain, comp) -+- CHANNEL A (gain, bass, mid, treble): clean -+- MIX - GRAPHIC EQ (12 bands)
                             +- CHANNEL B (the same knobs): clean .. rock --+
       - POWER valves (volume, boom, presence) - SPEAKER (size, how many) - LEVEL - limiter - out

The two channels run side by side on the same input, and MIX blends them (70 : 30 by default).
**A** is the clean one. **B** is the rock one: just as clean with its GAIN low, but from about 3 on the knob an
extra valve comes in (in the manner of a British "rocker" amp's dirty channel, made kind to a bass): a thick push in
the mids, a rounded top so the grit is smooth, and everything below 140 Hz going round that valve so the note
underneath stays solid. A wave beside each channel's name marks which is which: a sine for A, a triangle for B.

## Build

From this folder (CMake 3.22 or newer and a C++17 compiler; JUCE is downloaded on the first configure):

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release -j

Everything lands in `build/Basalt_artefacts/Release/` (`VST3/`, `Standalone/`, and `AU/` on a Mac).

- **Mac:** the AU (Logic: Audio FX > White Rose Audio > Basalt), VST3 and a standalone app; the plugins are copied into `~/Library/Audio/Plug-Ins/`.
- **Windows:** `Basalt.vst3` and `Basalt.exe`. Copy `Basalt.vst3` into `C:\Program Files\Common Files\VST3\`
  (or configure with `-DWRA_COPY_PLUGINS=ON` from an admin prompt to have the build do it).
- **Linux:** the VST3 (copied into `~/.vst3/`) and a standalone app (ALSA or JACK). Install JUCE's build dependencies
  first; see the [top-level README](../README.md#building-from-source).

## The panel

**The graph.** An analyser, 20 Hz to 20 kHz: the bass going in (orange), what comes out (yellow), and the amp's own
curve (off-white): its tone shaping (tone stacks, graphic EQ, BOOM / PRESENCE, speaker; not the valves' own gain), drawn about the
-36 dB line. 
**TUNER** (the graph's top right corner). The note you are playing, its frequency, and a strip 50 cents either side of
in tune (a tick every 10 cents): the marker is green within 3 cents, gold within 15, red beyond. It listens to the
bass itself, before the amp, and finds the fundamental even when a harmonic is louder (26 Hz to 520 Hz: a low B up
past the top of the neck). Measured against notes of known pitch it is within 0.5 cent up to C4.

**OUTPUT METER** (top bar). The output level, -54 to 0 dBFS at 2 dB a segment (green, gold for the 6 dB under the
top, red for the last 2), with a peak that holds for a second and a half. The lamp beside it: amber while the
limiter is holding peaks down (more than 1 dB), red if the output clips (limiter off, at full scale) or the limiter
is being crushed (more than 6 dB). Hover over it for the peak in dB.

**INPUT.** GAIN (-12 to +18 dB into the amp; the lamp goes red if the input itself is clipping), COMP (one knob:
from nothing, to an even sustain, to a squash) with a gain-reduction meter (3 dB a lamp).

**CHANNEL A / B.** GAIN (A: clean to 4, warm to 6, growl above; B: clean to 3, crunch to 6, rock above), BASS (90 Hz), MID (500 Hz), TREBLE (2.8 kHz), each +-13 dB.

**POWER.** MIX (A .. B), VOLUME (how hard the power valves are driven: clean to past noon, then they compress and
grind; the four valves at the top right glow), BOOM (up to +6 dB at 65 Hz), PRES (up to +6 dB above 2.6 kHz).

**GRAPHIC EQ.** Twelve bands, 40 Hz to 6.3 kHz, +-12 dB, before the power valves (so a big low boost also pushes
them harder). Click or drag a slider; double-click resets it; ON / OFF at the top right.

**SPEAKER.** Click the size (8, 10, 12, 15 inch) and the layout (1x1, 1x2, 2x2); right-click steps back.
Bigger cones go lower and stop sooner; more cones are fuller in the lows and smoother on top.
CAB OFF gives a direct out (for a separate cab, e.g. Cabinet). LEVEL is the output volume.
LIMIT is a soft ceiling just under full scale; its lamp shows the output level (dark blue: nothing, red: full).

Knobs: drag up / down (Shift = fine), double-click = default, or the scroll wheel.

## How it differs from the guitar amp

The valves are MOSAIC 50's (a triode stage whose bias leans when pushed; a push-pull pair on a sagging supply),
but fed for bass: nothing is cut above 20 Hz on the way in; the more a channel's GAIN, the more its lows are held
back before its valves and given back after them, so low notes stay notes and the growl comes from the mids;
the power stage is stiff and has headroom. Everything from the channels to the power valves runs at 4x the
sample rate.

Measured (`bass_test measure`): the oversampler is flat to 21 kHz and rejects out-of-band by 109 dB; aliasing with
everything at 10 is 86 dB under the note; the panel's curve matches the measured response within 1 dB; unity gain
at the defaults; about 5% of one core at 48 kHz.

## Files

    source/dsp/BassEngine.h    the amp (no JUCE); Curves: every filter, shared by the sound and the graph
    source/dsp/Valves.h        the triode and the power pair (from MOSAIC 50)
    source/dsp/Spectrum.h      the analyser's FFT
    source/PluginProcessor.*   parameters, state
    source/PluginEditor.*      the panel
    tools/bass_test.cpp        the offline bench, and `bass_test demo out.wav`
