# The formuls JUCE application

This folder contains the JUCE application that replaced the old Python/Tkinter
front end *and* the old standalone `formulsengine` binary (RtAudio + libpd).
It is one app that:

1. shows a window for choosing the **audio output device**, the **number of
   output channels** (2 = stereo mix, 14 = individual synth/bus outputs) and
   the **sample rate** (44.1/48/88.2/96 kHz, 48 kHz default -- see
   `kSampleRateChoices` in MainComponent.cpp to offer other rates),
2. on **Start formuls**, boots libpd *inside the app* (loading `src/pd/_main.pd`)
   and launches the bundled node.js build of **Open Stage Control** (the formuls
   GUI) as a child process, then lists the **web addresses the GUI can be
   opened at** (see below),
3. **records its own output to a WAV file** at the press of the **Record**
   button, matching the running sample rate and channel count (see below),
4. on **Stop formuls**, shuts both down again while the window stays open, so a
   different device or channel count can be chosen,
5. quits fully when the window is closed — stopping the engine and killing the
   Open Stage Control process it started,
6. quits when **the Pd patch asks it to** (see below).

## Source files

| File | What it does |
| --- | --- |
| `Source/Main.cpp` | App entry point; creates the main window, installs the look and feel, handles quitting. |
| `Source/MainComponent.h/.cpp` | The window contents: device/channel combo boxes, Start/Stop and Record buttons, status line. |
| `Source/AudioRecorder.h/.cpp` | Writes the engine's output to a WAV file on a background thread. |
| `Source/FormulsEngine.h/.cpp` | libpd embedded behind a `juce::AudioIODeviceCallback`; loads `_main.pd`, renders audio, receives patch messages. |
| `Source/OscBridge.h/.cpp` | Receives the control GUI's OSC on its own thread and hands each message to the patch, so parsing never runs on the audio thread. |
| `Source/PdOscOut.h` | The other direction: takes the patch's GUI-bound OSC (`[s formuls-osc-out]`) into a lock-free FIFO and sends it from a background thread, outside Pd's lock. The patch's own `[netsend]` made one system call per message while holding that lock, which stalled the audio callback on bursts. In plain Pd the patch keeps using `[netsend]`. See `docs/audio-dropouts/README.md`. |
| `Source/OpenStageControlProcess.h/.cpp` | Starts/stops the Open Stage Control server with `juce::ChildProcess`; also works out the GUI's web addresses. |
| `Source/FormulsLookAndFeel.h` | **All styling** — window title/size, colours, fonts, layout metrics. |
| `Source/ResourceLocator.h` | Finds the `pd/` and `gui/` resources both in the packaged app and in development builds. |
| `Source/SafetyLimiter.h` | Look-ahead peak limiter on the engine's way out, so nothing above its ceiling reaches the audio device (the recorder taps before it by default). JUCE-free, so `src/tools/limiter-probe.cpp` can check it on its own. |
| `formuls.jucer` | Projucer project. Generates `Builds/MacOSX` (Xcode) and `Builds/LinuxMakefile`. |

## The safety limiter

Every block passes through `SafetyLimiter` in `FormulsEngine::render()`, after
the de-interleave and **before** the VU meters and the audio device, so nothing
above its ceiling can reach the speakers. The **recorder tap sits before it**,
so a take holds the engine's own output — see *Where the recorder takes its
copy from* below.

It is there because nothing in the Pd patch limits anything: `fsynth.lib` sums
`POLYPHONY = 20` voices with no `1/N` normalisation, so one instance playing a
chord goes past 1.0, and `AUDIO_SAFETY______`'s flat 6 dB of headroom covers
about two voices at full velocity. Past that the audio device clamps. See
`docs/headroom/README.md`.

* **Ceiling** — −1 dBFS. Guaranteed, not approximated: no output sample exceeds
  it, and there is no final clamp behind it.
* **Latency** — a constant 128 samples (2.67 ms at 48 kHz), reported to plugin
  hosts by `FormulsPluginProcessor::prepareToPlay`.
* **Transparent below the ceiling** — quieter material comes out bit-identical,
  only delayed. The limiter is not a tone control and does nothing in normal
  use.
* **Gain linking** — channels 1–8 are four stereo stems (main, reverb,
  repeater, dry) and are linked in pairs so the image cannot shift; 9–14 are
  separate per-instance sends and each gets its own gain.
* **Off switch** — `FORMULS_LIMITER=off` bypasses it entirely (and then it adds
  no latency); `FORMULS_LIMITER_CEILING_DB` and
  `FORMULS_LIMITER_RELEASE_DB_PER_SEC` change the ceiling and the release rate.

### Where the recorder takes its copy from

By default the recording tap is **before** the limiter: `render()` copies the
de-interleaved block into `preLimiterStore` and hands *that* to the recorder,
while `limiter.process()` goes on to work in place on the device's buffers.
So the speakers are always protected, and the file is the engine as it played,
overshoot included.

That is safe because takes are **32-bit float** (`Source/AudioRecorder.h`).
Float WAV has no full-scale ceiling: a sample of 1.8 is stored as 1.8, exactly,
not clamped to 1.0. Pulling the gain down in post therefore recovers the
original shape with no distortion — nothing was ever lost to clipping. The
numbers only have to stay below 1.0 at the final 16- or 24-bit export.

Two consequences worth knowing:

* A pre-limiter take sits **128 samples ahead** of what the speakers emitted,
  because it skips the limiter's look-ahead delay. It matters only if you line
  a take up against a room recording of the same performance.
* Players and editors that assume 0 dBFS is the maximum will *show* the
  overshoot as clipping and may clip it on playback. The samples are intact;
  the meter is not lying about the level, only about the damage.

Set `FORMULS_RECORD_PRE_LIMITER=0` (or `off`, or `false`) to move the tap after
the limiter instead: the file then matches the room sample for sample and can
never exceed the ceiling, at the cost of recording the limiter's gain reduction
permanently into the take. Either way, `prepareRender()` logs which tap is in
use at startup.

On the 29 October 2026 take, with 3 dB of pre-gain to put the peaks back where
they were before the device clamped them, it engaged in 4% of the take, by a
mean of 2.1 dB and a worst case of 4.0 dB, for 0.9 dB of RMS loudness.

## The synth workers

The app computes the six synths on two worker threads, on Macs and Windows
machines with four or more physical cores (`FormulsEngine::start`). They come
out 64 samples (1.3 ms at 48 kHz) later and are otherwise identical.

* **Off switch**: `FORMULS_SYNTH_THREADS=0`, or another number for more or
  fewer workers. On Linux the app starts none unless this is set.
* **Activity Monitor** shows a higher CPU figure with the workers on. On a Mac
  that is mostly work done on the slower efficiency cores, not extra work.

Design and measurements:
[`docs/efficiency/README.md`](../../docs/efficiency/README.md#synth-workers-in-the-apps-and-plugins-dec-2026).

## Recording

The **Record** button sits next to Start/Stop and is enabled only while the
engine is running. The first press starts a take; the next press ends it and
opens a "save as" dialog.

The file always matches what the engine is actually producing:

* **Sample rate** — the rate the audio device really opened at, which is not
  always the rate that was asked for (`FormulsEngine::getActualSampleRate()`).
* **Channels** — one WAV channel per *selected* output channel, so "2 channels"
  gives a stereo file and "14 channels" gives a 14-channel file. This follows
  the combo box, not the hardware: if the device has fewer outputs than that,
  the channels it does not have are recorded as silence, so a 14-channel take
  keeps its channel numbering on any device.
* **Format** — 32-bit float WAV (`AudioRecorder::bitsPerSample`; set it to 24
  for 24-bit PCM). Float because nothing in the signal path limits the engine's
  output and an integer depth would hard clip the overshoot into the file — see
  `docs/headroom/README.md`. It does not stop the *live* output clipping; it
  keeps the recording recoverable. Files are 33% larger (384 KB/s stereo,
  2.7 MB/s at 14 channels). Files over 4 GB become RF64, which the JUCE writer
  switches to on its own, so long multichannel takes are not truncated.

Audio is written straight to a timestamped file in **`~/Music/formuls/`**
(falling back to `~/Documents/formuls`, then the temp folder) while recording;
the save dialog just *moves* that finished file wherever you want it. Nothing
is recorded to a scratch file that could be lost — if the dialog is cancelled,
or the app is closed mid-take, or Stop formuls is pressed while recording, the
audio is still in that folder and the status line says exactly where.

The audio thread only ever hands blocks to a
`juce::AudioFormatWriter::ThreadedWriter`, which copies them into a FIFO that a
background thread drains to disk — no disk I/O and no allocation happens in the
audio callback. `FormulsEngine` offers it every block it renders; the recorder
ignores them until a take is started, so recording costs nothing while idle.

## The control GUI addresses

Once the GUI server is running, the window shows a read-only panel listing
every address the GUI can be opened at, so nobody has to go hunting for the
machine's IP address:

```
Open the control GUI in a web browser:

On this machine:
   http://127.0.0.1:9001

On a tablet or phone on the same network:
   http://192.168.1.112:9001
   http://192.168.139.3:9001
```

The text is selectable (Cmd+C, or right-click for Copy) but not editable.

The addresses come from `OpenStageControlProcess::getBrowserAddresses()`,
which enumerates the machine's own network interfaces via
`juce::IPAddress::getAllAddresses()`. It deliberately does **not** parse the
addresses Open Stage Control prints to its stdout, so the panel does not break
if another program changes its log wording. Loopback (`127.x`) is listed once,
first and explicitly; self-assigned link-local addresses (`169.254.x`) are
skipped because no other device can reach them; multicast groups
(`224.x`-`239.x`, which Windows lists among its addresses) are skipped; IPv6 is omitted, since the GUI
is used over IPv4 and bracketed IPv6 URLs are painful to type on a tablet.

If the machine is on no network at all, the panel says so instead of listing
addresses.

The port is defined once, as `OpenStageControlProcess::guiPort` — it is used
both for the server's `--port` argument and for these URLs, so changing that
constant changes both. `patchOscPort` (9000) is the matching constant for the
UDP port the Pd patch listens on.

## Changing the styling of the main window

Open **`Source/FormulsLookAndFeel.h`** — it is the single place for all of it,
and its header comment is a how-to. In short:

* **Window title / size / resizability** — the constants in `formuls::style`
  (`windowTitle`, `windowWidth`, `windowHeight`, `windowResizable`).
* **The address panel** — `style::addressFill`, `style::addressText` and
  `style::addressFontHeight` (it uses the default monospaced font so the
  addresses line up).
* **Colours** — `style::background`, `style::widgetFill`, etc., plus the
  `setColour()` calls in the `FormulsLookAndFeel` constructor. Every JUCE
  widget exposes `ColourId` enums (e.g. `juce::TextButton::buttonColourId`);
  add a `setColour()` line for any of them to restyle that widget type
  app-wide, or call `setColour()` on an individual widget in
  `MainComponent.cpp` to restyle just that one.
* **Layout** — margins, control sizes and spacing are the `style::` layout
  constants, consumed by `MainComponent::resized()`.
* **Fonts** — `style::labelFontHeight` / `buttonFontHeight`; for full control
  override `getTextButtonFont()` / `getComboBoxFont()` etc. in
  `FormulsLookAndFeel`.
* **Custom drawing** — override `juce::LookAndFeel_V4` methods such as
  `drawButtonBackground()` or `drawComboBox()` in `FormulsLookAndFeel`.

## Quitting the app from the Pd patch

`FormulsEngine` subscribes to the Pd receive symbol **`formuls-quit`**.
Any message sent to it makes the app quit cleanly (stopping audio and the
Open Stage Control process). From anywhere in the patch:

```
[; formuls-quit bang(
```

`_main.pd` already does this where it used to say `; pd quit` (which was a
no-op under libpd): the Open Stage Control GUI sends OSC address `/pd` to udp
port 9000, and the patch turns that into `; formuls-quit bang` after a 500 ms
delay.

The plumbing: libpd runs with its *queued* message interface, so messages from
the patch land in a lock-free ring buffer on the audio thread and are delivered
on the GUI thread by a timer in `FormulsEngine` — the quit request arrives on
the message thread, where it is safe to tear everything down.

## Building

### macOS

From the repository root, `./build-macOS.sh` does everything (faust externals,
abl_link~, Open Stage Control + node download, libpd, the JUCE app) and
produces a self-contained `formuls-<version>.app`. Requirements: Xcode, JUCE
at `~/JUCE` (or `PROJUCER=/path/to/Projucer` in the environment), faust, wget.

To work on just the app:

```bash
# once: build libpd and give it an @rpath install name
cd src/libs/libpd && make UTIL=true EXTRA=true
install_name_tool -id @rpath/libpd.dylib libs/libpd.dylib
codesign --force -s - libs/libpd.dylib

# regenerate the Xcode project after editing formuls.jucer
~/JUCE/Projucer.app/Contents/MacOS/Projucer --resave src/app/formuls.jucer

# build + run
cd src/app/Builds/MacOSX
xcodebuild -project formuls.xcodeproj -configuration Release ARCHS=$(uname -m) ONLY_ACTIVE_ARCH=YES
./build/Release/formuls.app/Contents/MacOS/formuls
```

A development build run straight from `Builds/MacOSX` finds `src/pd` (and
`src/gui`, if you have downloaded Open Stage Control into it) by walking up
the directory tree — see `ResourceLocator.h` — and finds `libpd.dylib` through
a second rpath pointing back into `src/libs/libpd/libs`.

If JUCE is not at `~/JUCE`, open `formuls.jucer` in Projucer and update the
module paths (or edit the `MODULEPATH` entries in the file).

### Linux

`./build-linux.sh` is the equivalent (untested) script; it uses the
`Builds/LinuxMakefile` exporter and ships `libpd.so` in a `libs/` folder next
to the binary (matching the `$ORIGIN/libs` rpath set in `formuls.jucer`).

### Starting from the command line

`--start` presses Start on launch, using the system default output device (or
the first one), and prints the GUI addresses and status line to the console.
It works in normal builds, so it is the way to run formuls with no one at the
window, e.g. on Linux without a display: `xvfb-run -a ./formuls --start`.

If the engine does not come up -- no audio device at all on a headless box,
or a device that will not open -- the app prints the reason to stderr and
exits with status 1 instead of sitting at a window nobody can see, so a
service manager sees the failure.

### Test autostart

Building with the preprocessor definition `FORMULS_AUTOSTART_TEST=1` makes the
app pick the first output device and press Start by itself one second after
launch — handy for testing the engine without clicking:

```bash
xcodebuild -project formuls.xcodeproj -configuration Release \
  GCC_PREPROCESSOR_DEFINITIONS='$(inherited) FORMULS_AUTOSTART_TEST=1'
```

That build also logs the address panel's contents and the status line, and
reads a few environment variables so a whole run can be scripted:

| Variable | Effect |
| --- | --- |
| `FORMULS_TEST_SAMPLERATE` | Selects that sample rate instead of the default 48 kHz. |
| `FORMULS_TEST_CHANNELS` | Selects that channel count instead of the default 2. |
| `FORMULS_TEST_RECORD_SECONDS` | Records for that many seconds, then finishes the file with no save dialog and logs where it went. |
| `FORMULS_SNAPSHOT_PATH` | Writes a PNG of the window to that path four seconds after launch. JUCE renders it itself, so it needs no screen-recording permission. |

```bash
FORMULS_TEST_CHANNELS=14 FORMULS_TEST_SAMPLERATE=96000 \
FORMULS_TEST_RECORD_SECONDS=3 FORMULS_SNAPSHOT_PATH=/tmp/formuls.png \
  ./build/Release/formuls.app/Contents/MacOS/formuls
```

## Runtime resource layout

The app expects (in `formuls.app/Contents/Resources`, or next to/above a
development binary — see `ResourceLocator.h`):

```
pd/_main.pd              the patch loaded by libpd
pd/externals/            compiled faust + abl_link~ externals
gui/node                 node.js binary
gui/open-stage-control/  the o-s-c node package
gui/_main.json           the formuls control layout
```

The audio device is opened at the sample rate chosen in the window (48 kHz
default) with 512-frame buffers when possible; whatever the device actually
provides is fine — libpd is initialised at the device's real sample rate
(the status line says so if it differs from the request), and `FormulsEngine`
adapts libpd's fixed 64-frame ticks to any device buffer size.
