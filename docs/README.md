# formuls — what changed, why, and where the detail lives

A single index to the recent work on **`juce-port`**, the branch that will become
`main`. Each entry says what happened and why, gives the measured result where one
exists, and points at the document that carries the full argument.

Sections 1–11 landed between **1 and 4 September 2026**, in 31 commits on
`juce-port` (`git log main..juce-port`), and are kept as written then. `juce-port`
has since become `main`. Section 12 indexes the work of **9–17 November 2026**.
Earlier history is ordinary instrument development and is not covered here.

## Branch map

| branch | what it is |
|---|---|
| **`main`** | The live line of development. `juce-port` became `main`, and `juce-port` and `development` no longer exist (checked 17 Nov 2026). |
| `uxlog` | The appliance's logging variant; still runs the node GUI server (`FORMULS_NODE_GUI`). 63 commits not on `main`. |
| `alacarte-prototype` | A discarded experiment. **Nothing was ever merged from it.** Three fixes were *authored* there and re-made independently on the other branches (different SHAs, same change): the chorus fix, the Link tempo readout, and the prebuilt `abl_link~`. |
| `fxorder-crossbar` | Reorderable/bypassable effects chain. **Merged** (squashed, PR #12, `abd86f4`); the branch is gone. See [`fxorder/README.md`](fxorder/README.md). |

*(Historical, from before the merge:)* because those four `main` commits (`1be83bc`, `2c95a92`, `7de1b8a`, `40e5a28`) are
duplicates of work `juce-port` already has rather than ancestors of it, **`git log
juce-port..main` is not a list of things `juce-port` is missing.** Confirmed by
content: the only remaining difference in `src/faust/ffx.lib` between the two
branches is the `multiwave4` cleanup from the efficiency work, not the chorus fix.

## The documents

| document | covers |
|---|---|
| [`efficiency/README.md`](efficiency/README.md) | The Faust + Pd efficiency refactor: findings, results, options left unapplied, harness caveats. |
| [`efficiency/report.html`](efficiency/report.html) | The same efficiency findings as a presentation-layer report. A **snapshot**, not a live document: measured 3 September 2026 at `e360ce7`, with an inline note on the one table `480cc97` superseded. |
| [`efficiency/tools/README.md`](efficiency/tools/README.md) | How to re-derive every number above. |
| [`headroom/README.md`](headroom/README.md) | The master gain, why the output clips in polyphonic mode, what `clip~` and the alternatives cost perceptually, and why the existing polyphony count cannot drive an adaptive gain. Analysis first; since 9 Nov 2026 also the shipped float recording, safety limiter and 20 dB per-synth pad. |
| [`gui/README.md`](gui/README.md) | Why the control GUI disconnects, what each proposed fix is worth, what shipped, and the JUCE/WebView alternative costed. |
| [`gui/tools/README.md`](gui/tools/README.md) | The OSC/WebSocket load rig, step by step. |
| [`audio-dropouts/README.md`](audio-dropouts/README.md) | Clicks and dropouts: the record-stop click (unsmoothed synth parameters, fixed with `si.smoo`), the reset click (a GUI message holding Pd's lock longer than an audio callback, fixed by sending GUI OSC from the app and staggering the reset; the per-synth reset parses the GUI bus once and is spread over 10 ms), and random clicks from a virtual audio cable. How each was measured. |
| [`gui/fast-gui.md`](gui/fast-gui.md) | **Start here for the GUI build.** What the build does to the session before it ships (flattening, the tab-show patch, slider and sequencer compounds as single canvases), how Pd's addresses are kept through a server module, how it was verified, and how to work with it. Branch `gui-compounds`. |
| [`gui/session-size.md`](gui/session-size.md) | Why the session takes seconds to load and tabs lag: quadratic build from global listeners, canvas count on tab show. Build-time flattening (3× faster load, verified identical; **shipped**, `src/tools/flatten-session.py`), bespoke canvas compounds, multixy `pointsAttr` and a per-point interaction patch — all measured. |
| [`fxorder/README.md`](fxorder/README.md) | The reorderable, bypassable effects chain (`fxorder-crossbar` branch): the Faust crossbar, live-change duck and debounce, the modal chain strip, reset behaviour, the Feedback slider, measurements and known limits. |
| [`step-locks/README.md`](step-locks/README.md) | **Step locks**: a parameter value per sequencer step (STEP WRITE / MUTE / CLEAR), how the Pd and GUI halves connect, the OSC addresses, and the probe that tests it. |
| [`embedded-gui/README.md`](embedded-gui/README.md) | The in-process GUI server: the reimplemented protocol, slow and vanished tablets (including the SIGPIPE fix), resync on reconnect. |
| [`release.md`](release.md) | **Making a release:** one-off Developer ID and notarisation setup, signing the Mac app on your Mac (`src/tools/sign-macos.sh`), and the GitHub Actions workflow that builds Linux and Windows and drafts the release on a version tag. |
| [`../src/app/README.md`](../src/app/README.md) | The JUCE application: source layout, recording, GUI addresses, styling, building, test harness. |
| [`../src/prebuilt/README.md`](../src/prebuilt/README.md) | Why `abl_link~` ships prebuilt and must not be built locally on macOS. |
| [`../src/tools/README.md`](../src/tools/README.md) | `brand-osc.sh`, `patch-osc-perf.py`, `flatten-session.py`, `compile-compounds.py`, `bpm-probe`. |
| [`../src/tools/abl-link-repro/README.md`](../src/tools/abl-link-repro/README.md) | Minimal reproduction and root-cause trace of the Ableton Link tempo limit. |
| [`../INSTALL.md`](../INSTALL.md) / [`../README.md`](../README.md) | Build requirements and the user-facing feature list, both updated for the port. |

---

## 1. The front end became a JUCE application

**`2194d48`** — see [`../src/app/README.md`](../src/app/README.md)

The Python/Tkinter launcher **and** the standalone `formulsengine` binary (RtAudio
+ libpd) were replaced by one JUCE app in `src/app` that embeds libpd directly. It
picks the audio device, output channel count (2 = stereo, 14 = isolated synth and
bus outs) and sample rate; on **Start** it boots libpd on `src/pd/_main.pd` and
launches the bundled node build of Open Stage Control as a child process.

Two things it fixes rather than merely reimplements:

- It **lists the web addresses the control GUI is reachable at**, enumerated from
  the machine's own interfaces via `juce::IPAddress::getAllAddresses()` — so nobody
  has to look up their IP by hand. Loopback first, link-local skipped, IPv6 omitted.
- `pd quit` was a no-op under libpd, so the patch could never close the app. The
  patch now sends to the `formuls-quit` receive symbol, delivered on the message
  thread through libpd's queued interface.

Net: **−12,341 lines** (RtAudio, PyInstaller, the Tkinter script) for **+1,645**.
Build scripts drive Projucer + `xcodebuild` instead of PyInstaller. Python is no
longer a build or run dependency.

## 2. Repository hygiene

**`12b9d1f`**

A complete built `.app` bundle had been committed — 222 files, including
`libpd.dylib`, eight compiled Pd externals and a vendored Open Stage Control
distribution, all of it reproducible by `build-macOS.sh`. The old rules only
ignored `/build/` at the repo root. Tracked files: **312 → 88**, with `src/faust`
and `src/pd` untouched. Deliberately no `*.lib` rule — the Faust sources
`ffx.lib`, `fsynth.lib` and `fosc.lib` use that extension.

## 3. Ableton Link: tempo changes stopped after exactly 16

**`c737098`, `3c67d3d`, `a8d3d76`** — see
[`../src/prebuilt/README.md`](../src/prebuilt/README.md) and
[`../src/tools/abl-link-repro/README.md`](../src/tools/abl-link-repro/README.md)

Dragging the tempo slider stopped having any effect after 16 changes — the same
count at 30 ms, 100 ms and 300 ms steps, so a count rather than a rate. Reproduced
in a patch containing nothing but `abl_link~`, then traced into Link itself:
`Controller.hpp` holds a 16-entry `mClientStateFifo` that `setClientStateRtSafe()`
silently discards into when full, and **both** threads that should drain it are
dead in this embedding — the dispatcher's `condition_variable::wait_for()` never
returns, and the io context's `run()` returns immediately despite a live work guard.

The cause turned out to be **the build, not the source**: byte-identical source
built with a current Xcode (libc++ 2100) fails, and the Deken package build
(libc++ 1300) works. Deployment target, C++ standard, optimisation level and
`-ffast-math` were each ruled out by rebuilding. So the known-good arm64 binary
ships in `src/prebuilt/`, and `build-macOS.sh` prefers it, warning and falling back
to a source build if it is missing. Linux is unaffected and still builds from
source. `src/tools/bpm-probe` and `src/tools/abl-link-repro` are the harnesses for
re-verifying a refreshed binary — a broken one is silent until a performer drags
the slider.

`a8d3d76` restores this branch's `$ROOT`-based form of that conditional, which the
`main` merge had replaced with a relative-path version that worked only by
coincidence.

## 4. Two audio bug fixes carried over from the discarded prototype

**`fc0c9bd`** — *the chorus was notching 50 Hz all the time.* The chorus stage
summed its delayed copy at a hardcoded level of `1`, while the slider only drove
`depth` (the delay-time modulation). At `chorus = 0` the modulation collapsed and
the delay froze at a static 10 ms summed at unity gain — a fixed feedforward comb
`(1 + z^-10ms)` permanently in the path, with a total null at 50 Hz and −18 dB at
48/52 Hz. Because it sits after `fs.synth` it hit mono and polyphonic modes alike.
Level is now `log2(depth+1)`: zero at 0, unchanged at full depth.

**`c9cc7cf`** — the GUI tempo readout is driven from Link on its own address, so
the displayed BPM follows the session rather than the last value sent.

## 5. Efficiency: the synth and the idle control load

**`ace39e5`, `68365d9`, `f1f38cf`, `be0df71`, `4952fc1`, `8087a66`** (plus docs
`afde34d`, `544877f`, `5680863`, `e360ce7`, `3f304c6`) — full write-up in
[`efficiency/README.md`](efficiency/README.md), and the same findings as a
formatted report in [`efficiency/report.html`](efficiency/report.html)

Profiling put **50%** of all non-idle CPU in the `formuls~` synth, and found that
with DSP **off** the patch still burned **17.4% of a core** doing nothing —
the two master throttles fanning out to 427 automater instances. Nothing here
changes what the instrument does; the two changes that alter any number at all are
quantified and bounded in the document.

- **Faust hot path** — three `powf`, one `sinf` and one `tanhf` per voice per
  sample removed by tabulation (`x^2.7`, `sin(pi*x)`, `tanh(100*sin(pi*x))`) and by
  hoisting `pow(2, oscsliderange)` to control rate. Per-sample calls: `pow` 66→8,
  `sin` 24→5, `tanh` 22→2.
- **Pd control rate** — automaters bind the global throttle symbols directly
  instead of relaying them through `f.seq.automatermessage`; the automater LFO
  became a phase accumulator instead of `osc~` + `snapshot~` computing 48,000
  samples a second so 100 could be read; the automation playback clock binds the
  throttle directly; and 433 "couldn't create" errors from two objects disabled
  by a leading hyphen were removed along with the dead branches they fed.

| | before | after |
|---|---|---|
| synth throughput (`faust2bench`, shipping flags) | 58.9 MB/s | **74.9 MB/s (+27%)** |
| synth share of non-idle work in the running app | 50.4% | 45.7% (**17% cheaper**) |
| idle control-rate CPU, DSP off | 17.4% of a core | **3.8% (−78%)**, floor is 1.0% |
| runtime signal objects | 2,225 | 1,371 (−38%) |
| startup console | 876 lines | 10 |

Every behavioural change was checked rather than assumed: seven Faust A/B
scenarios agree to −74 dB or better; the tabulated pitch-slide curve is bit-exact
at both endpoints and deviates by at most **0.02 cents** mid-slide; old and new
LFOs match to 0.17% of modulation depth; and the two playback-clock deliveries
produce byte-identical tick sequences.

The document also records **three options left unapplied** — two as ready-to-apply
patches — including `option-C`, a live latent bug (`f.seq.automatermessage` is
created with one argument but reads `$2`, so `[r $2-trig]` is `[r 0-trig]` and a
`[spigot]` never opens). It is left unapplied because switching on dormant
behaviour is a decision about the instrument, not an optimisation.

And one methodological warning worth reading before repeating any of it: **`pd
-nogui -noaudio` with DSP on is not a valid way to compare DSP cost** — Pd's
polling scheduler spends slack spinning, so cheaper DSP measures as *more* CPU.

## 6. The GUI link: why it drops, and what actually fixes it

**`de704a6`, `dcc0393`, `868cbc8`, `661688b`, `5c80136`, `996fa10`** — full
write-up in [`gui/README.md`](gui/README.md)

The control interface becomes unreliable and disconnects when a lot of parameters
are automated. The mechanism, measured rather than argued: one OSC message becomes
**one WebSocket frame per client** (Open Stage Control's `Client.send` has no
coalescing and never reads `bufferedAmount`), and the client heartbeat **closes the
connection if no pong is handled within 3 s** — a main-thread timer queueing behind
every pending widget update. The server's own watchdog allows 25 s, so the client
always gives up first, which is exactly why it reads as "unreliable" rather than
"dead".

What shipped, in `src/tools/patch-osc-perf.py`, applied to the vendored package by
both build scripts:

- **Always** — `IpcServer.send` serialises its payload once instead of once per
  connected client. −4.5% server CPU at four tablets, no behavioural change.
- **Behind `--batch-ms N`** — coalesce broadcasts into one frame per N ms, using
  the `bundle` event the client has always handled but no server release sends.
  −64% server CPU and 83× fewer frames — but **+32% client work**, delivered in
  12 ms slabs instead of 0.1 ms slivers. Since a saturated tablet is what drops the
  connection, it is **off by default**.
- **Behind `--skip-prearg-search`** — short-circuits a lookup that is a guaranteed
  miss in this layout. Off by default: on its own it is a regression, and it only
  pays alongside packing.

Both build scripts also run `src/tools/brand-osc.sh` on the same unpacked package,
so the shipped client's greeting header reads `formuls 0.3.0-beta` and its browser
tab `formuls v0.3.0-beta`, rather than `Open Stage Control v1.31.0`. Same contract as the perf patch: matched on the
markup rather than a line number, a no-op on an already-branded tree, and a hard
build failure if the header ever changes. Builds up to and including
`formuls-0.3.0-beta.app` shipped unbranded — that script existed but nothing
called it.

**The one change that measurably fixed idle behaviour** (`868cbc8`) was a single
object. `SEQPOS_LED___` sent straight to `to-o-s-c-interface`, bypassing
`f.formuls.pd`'s `MESSAGE_THROTTLE`, so **all six instances streamed their
sequencer position at all times** — a message that lives inside a modal, and that
costs **710 µs of client JS** against 76 µs for a slider. Routing it through
`$1-message-collect` puts it behind the gate everything else uses:

| idle, one synth tab open | before | after |
|---|---|---|
| messages/s to the client | 81 | **46 (−43%)** |
| client main thread | 10.6% | **6.3% (−41%)** |
| handler p50 | 1.2 ms | **0.2 ms** |

Three findings in this work overturned the plan it started from, and are the
reason the document is worth reading before touching the GUI again:

1. **The `/GET` poll is load-bearing, not waste.** Deleting it was step 1 of the
   original plan. It is the *only* thing telling Pd which tab is selected —
   verified by putting a sink on the server's `--send` target and watching tab
   switches produce no OSC at all — and therefore the only thing driving the gate
   that keeps traffic down.
2. **The cost is not the widget.** `setValue` is 2.9 µs and `draw()` 0.5 µs; the
   70 µs is a **global `value-changed` broadcast** to every widget holding a
   linked-props binding, and formuls' clone-based layout makes nearly all ~1,500
   widgets listeners. The same message in a bare 75-widget session costs 7.8 µs.
   **Per-message cost is a property of the layout, not of the widget addressed.**
3. **Hiding a panel saves nothing.** An address the session defines costs the full
   69 µs even with its panel torn down and absent from the DOM, against 2.3 µs for
   an address it does not define. A 30× gap — the only lever is not sending.

**Packing** (step 3) was measured at **7.1× cheaper per value**, 20× with the
lookup patch, and implemented for one panel: the `fxa` xy pads on all six
instances now emit a single `/modfxa<n>` of 8 floats through the existing gate,
into a `canvas` overlay. `f.gui.modpack` is generated by `gui/tools/gen-modpack.py`
rather than hand-wired. **The saving is not yet realised** — it is additive until
the four per-pad streams are cut, and cutting them stops resets and state recalls
from moving the pads, so it needs the base-vs-modulation question answered first.
`996fa10` turns the overlay marker off in the meantime so the pads do not draw two
nodes for one value; the pipeline stays intact and measurable behind
`if (SHOW_MARKER)`.

The document also costs the **JUCE + WebView + React rewrite** honestly, correcting
the assumption behind it: JUCE has no HTTP or WebSocket server, and its Web*Relay
bridges only wire up the in-window WKWebView — it serves nothing to a tablet. Both
servers would be yours to write. **3–6 months**, and worth doing only after steps
1–3, at which point it is a port of a UI whose cost model is understood.

## 7. Recording

**`03a1285`** — see [`../src/app/README.md`](../src/app/README.md)

A **Record** button beside Start/Stop, enabled only while the engine runs. The file
matches what the engine actually produces, not what was requested: the rate the
device really opened at, and one WAV channel per *selected* output channel — so a
14-channel take keeps its channel numbering even on a stereo interface, with the
missing channels written as silence. 32-bit float, so any overshoot upstream of
the safety limiter is kept rather than clipped into the file
(`docs/headroom/README.md`), and automatically RF64 past 4 GB. The engine's
output passes through a −1 dBFS look-ahead limiter (`SafetyLimiter.h`, 128
samples of latency, `FORMULS_LIMITER=off` to bypass) before the meters and the
audio device, because the patch itself limits nothing — but the recorder taps
*before* it, so a take holds the engine's own output and may read above 0 dBFS.
Float stores that exactly, so pulling it down in post is lossless.
`FORMULS_RECORD_PRE_LIMITER=0` records the limited signal instead.

Audio goes straight to a timestamped file in `~/Music/formuls/` while recording and
the save dialog only *moves* it, so cancelling the dialog, pressing Stop mid-take
or closing the app never loses a recording. Nothing allocates or touches disk on
the audio thread — blocks go to a `juce::AudioFormatWriter::ThreadedWriter`.

## 8. The master bus was cut back

**`480cc97`, `f5ca88e`, `b0f3b05`, `a6942e0`, `d33e554`**

The OTT multiband compressor, digitaliser, stereo widener and bus-smashing limiter
were removed from the master bus, along with the crossover and stereo-width
controls that fed them, their Faust sources, and the 27 Open Stage Control widgets
that drove them. `f_looper.dsp` went too — nothing referenced it. The bus keeps the
**reverb, rolling spectral freezer and repeater**.

Three follow-ups closed the gaps that opened:

- `f5ca88e` — both build scripts stopped asking `faust2puredata` for the four
  deleted `.dsp` files, which had broken a clean build.
- `b0f3b05` — the feature list in `README.md` no longer advertises the removed
  effects.
- **`d33e554`** — a real regression: the reverb's wet signal left `MASTER_BUS_FX`
  through `throw~ $0-ott-l/r`, whose `catch~` objects went with the OTT. Between
  `480cc97` and this commit **the reverb never reached the stereo mix**, surviving
  only on its isolated 14-channel outlets. It now throws to
  `$0-limiter-l/r` alongside the repeater and freezer.

`a6942e0` removed the last documentation references to the à la carte branch — the
`FORMULS_TRACE` section (that env var belongs to the à la carte app, not this one)
and a stale `.gitignore` comment.

## 9. One investigation with no document of its own

A right-channel amplitude imbalance that tracked reverb send level was traced to a
single miswired connection in `MASTER_BUS_FX`: `#X connect 50 0 66 1` sent
`catch~ $0-ott-r` into the **gain** inlet of the dry-right `*~` instead of its
signal inlet, so the reverb return both missed the dry-right path and
amplitude-modulated its gain. Object 66 was the only occurrence of that shape in
`_main.pd` and all 60 abstractions.

**It was never committed as a fix.** `480cc97` deleted that whole dry/wet crossfade
along with the OTT, so the defect no longer exists — but it is recorded here
because the diagnosis is not written down anywhere else, and because the second
finding from the same session still stands: `widener` in `ffx.lib` used a
genuinely L/R-unequal Hass delay, `(l@(ma.SR/100) - r)`, gated by `max(0, w-1)` —
inaudible at the default width of 0.5, a left-biased comb above 50%. That effect
has since been removed.

## 10. The GUI loads 6× faster (branch `gui-compounds`)

See [`gui/fast-gui.md`](gui/fast-gui.md) for how it works, and
[`gui/session-size.md`](gui/session-size.md) for the measurements behind it.

Load and tab-switch lag came from the o-s-c client, not from Pd. The clone-based
layout makes nearly every widget a global listener, which makes load quadratic in
widget count. Every incoming message is also broadcast to every listener, and showing
a tab force-resizes all of its 400 canvases. The build now transforms the session
before it ships; `src/gui/_main.json` is still the file you edit:

- **A**: clones are inlined and static `@{parent.variables…}` references resolved.
  Verified identical prop by prop.
- **A+**: the tab-show resize is no longer forced.
- **B, C**: each slider compound (15 widgets) and each 128-step sequencer panel (385
  widgets) becomes one canvas. A server module translates, so Pd keeps every address.
  Gestures send byte-identical OSC, and state recall sends the same 7,140 messages.

| | original | all stages |
|---|---|---|
| widgets | 13,442 | 5,346 |
| load | 10.9 s | 1.8 s |
| per incoming message | 92 µs | ~23.5 µs |

Several tablets stay in step: the module mirrors each gesture to the other tablets,
which o-s-c could no longer do by address. This was checked with three browser
tabs, not yet with physical tablets or on a real touch screen.

## 11. Clicks and dropouts

See [`audio-dropouts/README.md`](audio-dropouts/README.md).

- **Record-stop click:** when a take stops, playback restarts from the take's
  first value. On synth parameters Faust didn't smooth, that jump clicked: the
  mono-mode oscillator frequency, `fmfreq`, `fmdepth` and `noise`. They now pass
  through `si.smoo` (`fsynth.lib`). The ADSR path and audio-rate modulation are
  untouched.
- **Reset click:** the global reset held Pd's lock for 65–69 ms, and the audio
  dropped out. Half of that was `[netsend]` making 7,354 system calls. The app now
  sends the patch's GUI OSC from its own thread (`PdOscOut.h`; plain Pd still uses
  `[netsend]`). The reset is also staggered per synth, with the release held until
  every synth has had its press. A reset now takes about 1 ms at once, plus
  about 3.7 ms per synth, 30 ms apart.
- **Per-synth reset buttons:** held Pd for 8–17 ms. The quantise listeners in
  `f.util.oscinparse` parsed every GUI-bound packet 30 times; `_main.pd` now
  parses the bus once (`to-o-s-c-parsed`). A press is also spread over 10 ms in
  three steps. Now 2.4–7.7 ms, with no missed deadlines.
- **Random clicks:** from the virtual audio cable bridging two clock rates, not
  from formuls.

## 12. November 2026

What changed on `main` between 9 and 18 November 2026, and where each is written up.

| when | change | commits | where documented |
|---|---|---|---|
| 9 Nov | Recording is 32-bit float, and taps **before** a new safety limiter (−1 dBFS ceiling) in the engine | `3526be6`, `9eb6ddc`, `e044e27`, `f9d6409`, `8d390af`, `ca12461` | [`headroom/README.md`](headroom/README.md), `AGENTS.md` "Recording" |
| 9 Nov | Gain structure: each synth instance padded by 20 dB, the patch's 6 dB dropped | `80a7a43`, `6c0f79d`, `f3cbb6b`, `076b061` | [`headroom/README.md`](headroom/README.md), "The gain structure" |
| 10 Nov | Version 0.3.3; `version-check` added as `main`'s required check | `fe84a14`, `25a6a9d` | [`release.md`](release.md) section 2 |
| 11 Nov | Mac plugins Developer ID signed and notarised | `539603c`, `174ee2e` | [`release.md`](release.md) section 4, [`plugin/README.md`](plugin/README.md) |
| 11 Nov | Relicensed GPLv3-or-later; DCO sign-off, `.mailmap`, SPDX headers | `9e0a1bd`, `7ebda06` | `CONTRIBUTING.md`, `AGENTS.md` "Licensing" |
| 13 Nov | Patch layout tidied; dead debug plumbing and the `POLYPHONY_PARSE` subpatch removed | `851934b`, `156bf8f`, `31f59fb` | commit messages; `headroom/README.md` notes the removal |
| 13 Nov | Sequencer Rate Multiply menu interactive again inside its modal | `74a5321` | commit message only (a one-widget fix) |
| 13 Nov | A tablet vanishing no longer kills the app or plugin host (SIGPIPE) | `d1ee7d5` | [`embedded-gui/README.md`](embedded-gui/README.md) |
| 16 Nov | Record arming and FX order wrapped in subpatches (`LAZY_RECORD_ARMING`, `FX_ORDER`); no behaviour change | `b1184fa`, `a6eeef9` | commit message; the behaviour is in [`audio-dropouts/README.md`](audio-dropouts/README.md) "Fix 3" |
| 17 Nov | FX send reset reaches the GUI as OSC (it logged `no method for 'fxsend1'` on every synth reset) | `0b76855` (PR #56) | commit message; summary in [`ai-action-summary`](ai-action-summary/ai-action-summary.md) |
| 16–17 Nov | **Step locks** | PR #57, `9f92639`..`7e9b175` | [`step-locks/README.md`](step-locks/README.md) |
| 17 Nov | With ADSR on, Filter Pitch Track moves the filter only when the envelope triggers, matching the pitch Faust samples then | PR #59 | the commit message and the `RESONANT_FILTER____` comment in `f.util.oscinparse.pd` |
| 17 Nov | STEP SEQUENCER modal 98% of the screen height (was 90%), so its mode buttons are about 9% taller | PR #59 | the commit message |
| 17 Nov | Version 0.3.4 (bump in 12 files) | `3fb2822` (PR #60) | [`release.md`](release.md) |
| 18 Nov | **0.3.4 released**: Mac app and plugins notarised and stapled; formuls-embedded image `formuls-20261117-x86_64.img` built from the same commit | tag `v0.3.4` | [`ai-action-summary`](ai-action-summary/ai-action-summary.md), [GitHub release](https://github.com/jrdooley/formuls/releases/tag/v0.3.4) |
| 18 Nov | Step locks: edits while writing a step are silent; an EDIT menu in the STEP SEQUENCER modal shows any synth parameter there | branch `param-step-seq-additions` | [`step-locks/README.md`](step-locks/README.md) |
| 21 Nov | Quantise acts after the automation (delay time, AM frequency, attack/decay/release; FM's quantiser gets equal bins); decay quantise reached Faust for the first time; attack/decay/release quantise to 0.125-4 beats at the master tempo | branch `fixes-0.3.5` | Pd comments in `f.util.oscformat.pd` and `f.util.oscinparse.pd`; [`ai-action-summary`](ai-action-summary/ai-action-summary.md) |
| 21 Nov | STEP CLEAR is held + tap, one step; the three step buttons moved above FREQ SNAP; X/Y hold in the sequencer modal; menus kept inside it; reset-row layout; TEST TONE button removed; KEYS hidden; version 0.3.5 | branch `fixes-0.3.5` | [`step-locks/README.md`](step-locks/README.md), [`ai-action-summary`](ai-action-summary/ai-action-summary.md) |

## 13. December 2026

| when | change | commits | where documented |
|---|---|---|---|
| 18 Dec | **Pitchshift replaced.** `ef.transpose(1024,512)` never produced the target pitch: its two read heads were out of phase, which put partials on a 47 Hz grid at +12 (15–92 cents off, 8–17 % tremolo), the ring-modulation sound. Now a pitch-synchronous 4-head granular shifter locked to `oscfreq`: 0 cents on single notes, no tremolo, same attacks; chords and inharmonic FM improve less. CPU 6.2 → 17.5 ns/sample on a Mac; not yet measured on the N97 | branch `pitchshift-psync` | [`pitchshift/README.md`](pitchshift/README.md) |
| 18 Dec | **Saturation drive 2 (was 1.57).** THD at full saturation rises by a third to two-thirds (13.0 → 17.3 % at full-scale input, 4.5 → 6.7 % at half); the wet path is scaled by 0.848 so loudness stays within ±0.7 dB of before across input levels | branch `saturation-drive-2` | the comment above `saturation` in `src/faust/ffx.lib` |
| 24 Dec | **BPM can be modulated**: chaos, LFO, external mod and depth now act on the mixer's BPM slider (0–1 = 0–240 BPM, clipped to 1–240), and the slider follows. Also rounds the tempo: 63, 125, 126 and 127 used to play 1 BPM slow | branch `bpm-modulation` | the comment in `_main.pd`, `TEMPO_&_PITCH` |
| 24 Dec | **Freezer LFO and external mod fixed.** The Rolling Freezer Level slider ignored both: the GUI sends `rollingfreezerlevel...`, Pd listened for `rollingfreezerwetlevel...`. Transpose, level and dry level LFOs also had their rate and depth curves applied twice; a half-way rate slider now runs at 0.322 Hz, as on the synth sliders | branch `fix-freezer-modulation` | the comment in `f.util.lfoparse.pd` |
| 24 Dec | **Freezer repeater send and feedback can be modulated**: the GUI drew chaos and LFO layers that Pd never read. Global Reset now resets feedback in the engine (only its fader went to 0 before) and clears the chaos and LFO widgets of dry level, repeater send and feedback. A modulated transpose slider shows the step that is playing | branch `freezer-remaining-modulation` | the comment in `_main.pd`, `ROLLINGFREEZER` |
| 24 Dec | **Modulation works from launch.** Chaos, LFO and external mod did nothing on any synth, sequencer or freezer control until that control had been moved once: the automater's record-pause gate starts shut and only a GUI value opened it. Switching modulation on now opens it too | branch `modulation-at-launch` | the comment in `f.seq.automater.pd`, `RECORD_GUI_UPDATE_PAUSE` |
| 27 Dec | **The six synths run on worker threads**, one tick (1.3 ms) later and otherwise identical, and the audio thread is real-time on Linux. On by default in the Mac and Windows apps, the plugins (which now report 192 samples of latency) and formuls-embedded | PRs #77 (Linux), #80 (Mac), #81 (Windows), #82 (plugins); formuls-embedded PRs #18 and #20 | [`efficiency/README.md`](efficiency/README.md) "Synth workers", [`plugin/README.md`](plugin/README.md) |
| 27 Dec | **Fewer slow callbacks**: the 427 automaters shared one 10 ms and one 40 ms clock, now staggered by synth, and the freezer's FFTs run only while it is in use and no longer land on neighbouring ticks | PR #77 | the commit messages |
| 28 Dec | **Version 0.3.6** (bump in 12 files); the README covers Windows, Linux and the plugins | branch `release-0.3.6` | [`ai-action-summary`](ai-action-summary/ai-action-summary.md) |

---

## Open decisions and known-live findings

Nothing below is a bug introduced by this work; each is a judgement about the
instrument that the code deliberately leaves to its author.

| | where | the decision |
|---|---|---|
| **Base vs. modulated value** | [`gui/README.md`](gui/README.md), "Step 3" | Packing only pays once the per-pad streams are cut, which stops resets and state recalls moving the widgets. Option **A** (canvas draws everything, widgets move only on touch) or **B** (widgets show what the player set, overlay shows modulation). Both are redesigns of the instrument's visual feedback. |
| **Polyphony** | `efficiency/option-B-polyphony-12.patch` | `POLYPHONY` is 20 and every voice is computed then multiplied by zero in three of four modes. 12 buys +44% synth throughput; the cost is how many releasing voices can overlap. |
| **`$2-trig` never fires** | `efficiency/option-C-wire-up-automater-trig.patch` | A live latent bug. Fixing it switches on dormant behaviour. |
| **`oscinparse` half-wired** | [`efficiency/README.md`](efficiency/README.md) | Three of five `[sel 1]`→`[pipe 30]` chains have no output connection — an edit that stopped halfway. Reported, not removed. |

## When `juce-port` became `main` (done)

This section was a pre-merge checklist. `juce-port` is `main` now and the branch
is gone, so the comparisons below cannot be run; they are kept for the record.

- `git log juce-port..main` listed four commits that were **duplicates, not
  missing work** (see Branch map). Verified by content, not by ancestry.
- `alacarte-prototype` has never been merged into anything. An earlier version of
  this line concluded it could therefore be deleted — **it cannot.** Never merged
  means its commits exist *only* there: 21 of them are on no other branch
  (checked 11 Nov 2026 with
  `git rev-list origin/alacarte-prototype --not <every other origin ref>`).
  Deleting the branch loses them. Test containment that way, not with
  `git merge-base --is-ancestor`, which only asks about the tip.
- `src/pd` is copied into the app bundle at build time, so editing `src/pd/_main.pd`
  has no effect on an already-built app — see the note in
  [`../src/tools/README.md`](../src/tools/README.md).
