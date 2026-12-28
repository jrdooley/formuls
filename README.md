# formuls
*formuls* is an experimental electronic musical instrument for synthesising and sculpting sound live!

![alt text](https://github.com/jrdooley/formuls/blob/main/formuls_image_1.png)

*formuls* makes sound synthesis easy for the beginner, while opening up a plethora of creative sonic possibilities to the seasoned sound designer. Using an intuitive, novel touchscreen-based interface, *formuls* can sculpt primary sounds into kaleidoscopic meshes of finely tuned timbres and pulsating rhythms. Harnessing the power of simple gestural interactions typically used to operate smartphones and tablets, complex sound synthesis techniques are easy to access, control and explore, reducing the required instrumental technique to finger taps, drags and swipes.

This software uses [JUCE](https://juce.com/), [libpd](https://github.com/libpd/libpd), [Faust](https://faust.grame.fr/) and [Open Stage Control](https://openstagecontrol.ammd.net/).

***
### Instrument features
- 6 x polyphonic 2 operator FM synthesisers, each with integrated audio effects and generative polyrhythmic sequencer.
- Touchscreen interface accessed via a web browser on an iPad/Android device.
- Record and automate gestural interactions with parameters.
- Modulate parameters, including the tempo, with LFOs, 'chaos', and audio signals from other synth instances.
- Master bus effects including reverb, rolling spectral freezer and repeater effect.
- Microtonal scale tuning.
- Ableton Link integration.
- Runs as an app or as a plugin in your DAW.
- Can spread its synths over several processor cores.

![alt text](https://github.com/jrdooley/formuls/blob/main/formuls_image_2.png)

***
### Running the app
Download the [latest release](https://github.com/jrdooley/formuls/releases/latest):

| your computer | app | plugins |
| --- | --- | --- |
| Mac with Apple Silicon | `macOS-arm64.zip` | VST3 and Audio Unit: `macOS-arm64-plugins.zip` |
| Windows, 64-bit | `windows-x64.zip` | VST3: `windows-x64-plugins.zip` |
| Linux, x64 | `linux-x64.tar.gz` | VST3 and LV2: `linux-x64-plugins.tar.gz` |

The Mac downloads are signed and notarised, so they open without a warning. The Windows ones are not signed, so Windows may warn you the first time. *formuls* is developed and played on Apple Silicon Macs and on a small Linux PC. The Windows version is built and checked automatically but has had little use on real computers—YMMV! There is no build for Intel Macs.

To install a plugin, unzip it, copy it to your plugin folder and rescan in your DAW:

- **Mac:** `~/Library/Audio/Plug-Ins/VST3` for `formuls.vst3`, `~/Library/Audio/Plug-Ins/Components` for `formuls.component`
- **Windows:** `%LOCALAPPDATA%\Programs\Common\VST3`
- **Linux:** `~/.vst3` or `~/.lv2`

The plugin's window shows the web address of its control GUI. There is more in [formuls as a plugin](docs/plugin/README.md).

To run formuls:
- Launch the formuls app.
- Select your audio output, the number of output channels (2 is default, though you can isolate each individual synth channel as well as master bus effects — see the channel map below), and the sample rate (48 kHz is default; if your audio interface cannot run at the chosen rate, formuls uses the nearest rate it can and tells you).
- Click "Start formuls". The app then lists every web address the control GUI can be opened at — you no longer need to look up your computer's IP address yourself.
- To access the control GUI on the computer running the formuls app, launch a web browser and go to the address listed under "On this machine" (127.0.0.1:9001).
- To access the control GUI on an iPad or Android tablet, make sure your touchscreen device is connected to the same network as the computer, then open a browser tab on your device and go to one of the addresses listed under "On a tablet or phone on the same network" (for example, 192.168.0.1:9001). If more than one is listed, try them in order — a computer connected to several networks has an address on each. Note: the interface is designed with large screens in mind, ideally 12" (or bigger).
- Click "Stop formuls" to shut the sound engine and control GUI down without quitting the app; closing the window quits formuls entirely.

***
### Output channels
With the channel count set to 14, each synth and each master-bus effect comes
out on its own channel, for multitrack recording or separate processing:

| channel | what it carries |
|---|---|
| 1–2 | master stereo mix (what 2-channel mode plays) |
| 3–4 | reverb, left and right |
| 5–6 | repeater, left and right |
| 7–8 | rolling freezer, left and right |
| 9–14 | synths 1 to 6, one mono channel each |

The six synth channels are each the average of that synth's own stereo pair, so
they carry no panning, and they are taken before the master volume — the master
mix and the effect returns are after it.

***
### Demos
Watch the video below introducing formuls:

[![alt text](https://img.youtube.com/vi/Z_R3phNMLHo/0.jpg)](https://youtu.be/Z_R3phNMLHo)

Listen to music made with formuls (the instrument) by formuls (the artist who made the instrument):

[https://www.subvert.fm/formuls](https://www.subvert.fm/formuls)

***
formuls is free software, licensed under the [GNU General Public License v3.0 or
later](https://www.gnu.org/licenses/gpl-3.0.html). You may use, study, change and
redistribute it, including commercially; if you distribute it, modified or not,
you must pass on the same freedoms and the source. See [LICENSE](LICENSE).

It is built on other people's work under their own licences, some of it copyleft:
see [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md). The JUCE framework is used
under a commercial JUCE licence rather than its AGPL option, so no JUCE source
obligation passes to you; to build formuls yourself you need your own JUCE
licence, which may be the free AGPLv3 one.

Patches are welcome; see [CONTRIBUTING.md](CONTRIBUTING.md), which explains the
sign-off requirement and why it exists.

Copyright (C) 2014-2026 James Dooley aka formuls.
