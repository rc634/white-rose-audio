# White Rose Audio

Free, open-source audio plugins for Mac, Windows and Linux.

| | What it is | Comes as |
|---|---|---|
| **[Basalt](basalt/)** | a valve bass amp: two channels, a 12-band graphic EQ, a speaker, an analyser and a tuner | VST3 · AU (Mac) · standalone app |
| **[White Rose Tape](tape/)** | a tape echo / looper: one tape in mono, two in stereo | VST3 · AU (Mac) |

<p><img src="basalt/panel.png" width="49%" alt="Basalt"> <img src="tape/panel.png" width="49%" alt="White Rose Tape"></p>

**Jump to:** [Mac](#mac) · [Windows](#windows) · [Linux](#linux) · [Finding them in your DAW](#finding-them-in-your-daw) ·
[Playing through Basalt](#playing-through-basalt-no-daw) · [Using the tape](#using-white-rose-tape) · [Building from source](#building-from-source)

## Download

Get the zip for your system from **[Releases](https://github.com/rc634/white-rose-audio/releases/latest)**:
`Basalt-macOS.zip`, `Basalt-Windows.zip`, `Basalt-Linux.zip`, and the same three for `White-Rose-Tape`.
Then follow the steps for your system.

(The tape's files are called `Tokki Tape`, its old name; your DAW lists it as **White Rose Tape**.)

## Mac

Logic, GarageBand, Ableton Live, Reaper, and any other AU or VST3 host. Apple Silicon and Intel, macOS 11 or newer.

1. Unzip. The plugins aren't signed with an Apple developer ID, so macOS will block them until you clear the download flag.
   In Terminal:

       xattr -dr com.apple.quarantine ~/Downloads/Basalt-macOS

   (or `~/Downloads/White-Rose-Tape-macOS`).
2. Copy the files into place. In Finder: **Go › Go to Folder…** (⇧⌘G), paste the path, and make the folder if it isn't there.
   - the `.component` (AU: Logic, GarageBand) → `~/Library/Audio/Plug-Ins/Components/`
   - the `.vst3` → `~/Library/Audio/Plug-Ins/VST3/`
   - `Basalt.app` (the standalone) → `/Applications`
3. Restart your DAW. In Logic or GarageBand: a track's effect slot › **Audio Units › White Rose Audio**.

## Windows

Ableton Live, FL Studio, Reaper, Cubase, Studio One, Bitwig, and any other VST3 host. 64-bit Windows 10 or 11.

1. Unzip.
2. Copy the `.vst3` into `C:\Program Files\Common Files\VST3\` (Windows asks for admin permission).
3. `Basalt.exe` (the standalone) runs from anywhere. It isn't signed, so the first time Windows may say
   *Windows protected your PC*: click **More info › Run anyway**.
4. Restart your DAW, or rescan its plugins (see below).

## Linux

Reaper, Bitwig, Ardour, Carla, and any other VST3 host. 64-bit (x86_64), built on Ubuntu 22.04, so it runs on that or newer
(Debian 12, Fedora 36+, and so on).

1. Unzip.
2. `mkdir -p ~/.vst3 && cp -r Basalt-Linux/Basalt.vst3 ~/.vst3/` (the same for the tape's `.vst3`).
3. The standalone: `./Basalt-Linux/Basalt`. It uses ALSA or JACK; on a PipeWire system, `pw-jack ./Basalt-Linux/Basalt` runs it through JACK.

## Finding them in your DAW

Most DAWs find new plugins when they start. If yours doesn't:

| DAW | |
|---|---|
| Logic Pro | **Logic Pro › Settings › Plug-in Manager**, select them, **Reset & Rescan Selection** |
| Ableton Live | **Settings › Plug-Ins**: turn on **Use VST3 Plug-In System Folders** (and, on a Mac, Audio Units), then **Rescan** |
| Reaper | **Preferences › Plug-ins › VST › Re-scan** |
| FL Studio | **Options › Manage plugins › Find plugins** |
| Cubase | **Studio › VST Plug-in Manager** |
| Bitwig Studio | **Settings › Locations**: leave the system VST3 folders on |
| Ardour | **Preferences › Plugins › Scan for Plugins** |

## Playing through Basalt (no DAW)

The standalone app turns a computer and an audio interface into a bass amp.

1. Plug the bass into the interface's instrument input (*Hi-Z* or *INST*).
2. Open Basalt and click **Options › Audio/MIDI Settings…** at the top of the window.
3. Choose your interface. Mac: *CoreAudio*. Windows: *Windows Audio (Exclusive Mode)* gives the least delay. Linux: *JACK* or *ALSA*.
   Turn on only the input your bass is plugged into, and pick your headphones or speakers as the output.
4. Untick **Mute audio input**. It starts ticked so a laptop's own mic and speakers don't howl.
5. Set the buffer size to 128 samples or less for a tight feel, and raise it if you hear crackles.

Your settings are kept between sessions. **Options › Save current state…** saves a sound to a file.

**In a DAW,** put Basalt first on a mono track with a DI'd bass. On a stereo track it plays both sides mixed to one.
It adds no latency, so you can monitor through it while recording. Every knob is explained in [basalt/README.md](basalt/README.md).

## Using White Rose Tape

Insert it on a track, or on a send/aux with **DRY** at 0. A mono track gets one tape, and a stereo track gets two
(left and right, each with its own TIME). A mono source on a stereo track spreads wide. FEEDBACK past 100% holds a loop.
Every knob is explained in [tape/README.md](tape/README.md).

## Building from source

You need CMake 3.22 or newer, git, and a C++17 compiler: the Xcode command-line tools (Mac),
Visual Studio 2022 or newer with *Desktop development with C++* (Windows), or GCC or Clang (Linux).
JUCE is downloaded on the first configure. Each plugin builds on its own, from its folder:

    cd basalt                  # or: cd tape
    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release -j

The results are in `build/*_artefacts/Release/`. On Mac and Linux the plugins are also copied into your plugin folders.
Options: `-DWRA_COPY_PLUGINS=OFF|ON` (it is off on Windows, where copying needs admin), and `-DJUCE_DIR=/path/to/JUCE`
to use a local JUCE. The offline test benches are `build/bass_test` and `build/tape_test measure`.

On Linux, install JUCE's build dependencies first (Debian / Ubuntu names):

    sudo apt install build-essential cmake git libasound2-dev libjack-jackd2-dev libfreetype-dev libfontconfig1-dev \
      libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev libxi-dev \
      libegl-dev libglu1-mesa-dev mesa-common-dev

GitHub Actions builds both plugins on all three systems for every push (the zips are under **Actions**).
Pushing a version tag publishes a release with them:

    git tag v0.1.0 && git push origin v0.1.0

## Licence

[AGPL-3.0](LICENSE). Use them, share them and change them freely. If you share a changed version, share its source
under the same licence. The music you make with them is yours. Built with [JUCE](https://juce.com) (used under the AGPLv3).
VST is a registered trademark of Steinberg Media Technologies GmbH.
