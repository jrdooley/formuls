# Claude Activity History

This file acts as a summary file of Claude's activity during a session. At the end of each session, tell Claude to "append a short session summary to docs/claude/CLAUDE.md and copy over any artifacts generated that are currently outside the working branch".
---

## 4 September 2026 — audio crackling, then the filter

Started from two reports: a click when the automation record button is
deselected, and artefacts when the `pitchshiftpitchmix` pair is automated. Both
were suspected to be regressions from the preceding "quick fixes" session. **They
were not** — verified, not assumed.

Ten commits, `0642f24..4cff632`, pushed to `juce-port`.

### Fixed

**`faust: smooth pitchshiftmix and fxsend` (236b19c).** Both are gains into
`si.interpolate` and both were being rewritten as hard steps every 10 ms by the
parameter throttle. `pitchshiftmix` crossfades dry against a ±24 semitone
`ef.transpose` copy, so every step was a discontinuity between two very different
signals — the reported artefact. Every comparable wet/dry in `ffx.lib` already had
`si.smoo`; these two were the outliers, and `git log -S` shows `pitchshiftmix`
never had it. Compile-checked with the build's own flags.

**`pd: stop the filter pad's two nodes broadcasting on its shared address`
(46036eb).** The Filter Frequency/Q pad is one multixy assembled from two
`f.util.oscformatxy` instances, and each was also broadcasting its own
half-length pair on the pad's address. `f.formuls`'s `MESSAGE_FILTER` is meant to
block that and cannot — it routes on the selector, but `oscformat` has already
turned the message into a byte list whose selector is `list`. Harmless in
practice (o-s-c ignores wrong-length arrays) but a trap for whoever next changes
the pad's point count. `f.util.oscformatxy` now takes an optional twelfth
argument to keep an instance's GUI value off the wire; unflagged instances are
unaffected because an unsupplied `$n` expands to 0.

**`pd: delete submodroute's channel 7 signal path` (4cff632).** Removed
`[r~ 7-m] → [*~] → [throw~ $0-out]` and its gain leg. Worth recording *why*
deletion rather than repair: `[r~ n-m]` pairs with `[s~ $1-m]` inside
`f.formuls~`, and `_main.pd` creates instances 1–6 — so `7-m` has never had a
writer. The branch was silent long before it was parked as `-r~ 7-m`. The channel
7 control side is deliberately left wired.

Also committed, authored in the preceding session rather than this one:
`0642f24` (build scripts finally call `brand-osc.sh`), `53bcc6e` (reset coverage
across the widget set, plus three argument bugs of the same shape), `53df17b`
(the automation clock's dead receive), `d709d60` (the docs index).

### Diagnosed, deliberately not fixed

**The click on record release.** Automation playback is armed as soon as
recording starts, so the first beat *during* a take sets the read head running
underneath it; releasing record swaps the output onto that head mid-gesture and
the parameter steps by an arbitrary amount. Measured +0.72, −0.19, −0.48 and
−0.25 for the same gesture, varying only with when record was pressed relative to
the beat. Not a regression: `--rev 2194d48`, which predates the JUCE front end
and all the efficiency work, reproduces it exactly.

A gate on `clockin` fixes it — the parameter holds its last live value until the
next beat, then playback starts from index 0, and a gesture returning to its
start loops with no step at all. Built, verified, then **reverted on request**:
it changes where the loop's phase comes from, which is a decision about the
instrument rather than a bug fix. The exact place it goes is named in
`src/tools/README.md`.

**The filter pitch-track dead zone.** With pitch track on the cutoff is
`clip(node + carrier, 0, 1)`, and faust maps that onto MIDI 0–136, so node and
carrier share one range and the node's usable travel is only `1 − carrier`.
Measured **42% of frames pinned at the ceiling** with the node at 0.3 and the
carrier sweeping, and a node move from 0.3 to 0.6 in that region changing nothing
— the "moving the node doesn't adjust the cutoff" half of the report. Left in
place on request. Both candidate mappings are ready in `docs/filter/` as patches,
verified to apply and to remove the dead zone entirely.

**The node jumping** turned out not to be a patch fault. A `ws-watch.js` capture
of the live app showed Pd echoing back recent-but-superseded positions 65–470 ms
late; consistent with record having been armed on that widget by accident, and it
stopped reproducing afterwards. Same mechanism as the click above — playback
replaying a take while it is still being made.

### Tools added

**`src/tools/automation-probe.py`** drives one `f.seq.automater` headless the way
the app does and reports every step in the value reaching faust. No audio device,
no GUI, no externals, no built app. `--gesture hold` is the control — it must
report nothing. `--rev` probes a git revision instead of the working tree, which
is how the "is this a regression?" question got answered in one command rather
than by argument.

**`docs/gui/tools/ws-watch.js`** connects to a running app's o-s-c server as an
extra headless client and prints the frames it receives. No browser console, no
change to the client, and nowhere near the OSC ports `osc-sink.py` must avoid
while the app is live. It settled the node-jump question in one capture after two
headless rigs had failed to reproduce it.

### Worth carrying forward

- **Nothing in the Pd value path smooths.** The `[line 0 5]` in
  `VALUE_READ_EVOLUTION_SEND` only ever receives bare floats, so it passes them
  straight through. Whether a jump is audible depends entirely on whether the
  faust parameter carries `si.smoo`. Still unsmoothed: `gatethresh`,
  `phaserdepth`, `phaserfeedback`, `sustain`, `fmdepth`, `fmfreq`, `noise`,
  `oscsliderange`.
- **Client and Pd frames are distinguishable in a capture.** The client sends the
  widget's configured decimals, Pd echoes full float precision. That is how to
  tell which side wrote a value when both target the same address.
- **Three variants of one Pd-file-editing trap cost time today.** An `#X obj`
  inserted mid-list silently renumbers every connection after it. The ROOT
  canvas's connect block is the *trailing* run of `#X connect` lines — the first
  one in the file belongs to a nested subpatch. And a comment record without its
  `#X ` prefix makes Pd try to create an object called `text`. Every one was
  caught by loading the patch afterwards and reading the console, which is now
  the routine after any hand edit.

---

## 5 September 2026 — VU meters, sequencer modal fix, screenshot tool, AGENTS.md

Full session on `juce-port`. Four distinct tasks plus repo setup.

### Commits

`a0213f5` — `docs: add AGENTS.md for the juce-port branch`
`55d5f95` — `gui: add stereo VU meters and right-justify Record button`
`eaf7ec6` — `gui: add screenshot button, fix sequencer modal, load O-S-C state file`
`c2ad0ee` — `gui: fix screenshot button — directory chooser and ChildProcess`

### 1. AGENTS.md

Created `AGENTS.md` for the `juce-port` branch — a compact instruction file for
future AI sessions covering build prerequisites, JUCE architecture, directory
layout, signal flow, critical gotchas (abl_link~ Xcode bug, Faust `.lib` files,
Pd patch copy trap, `formuls-quit` mechanism), diagnostic tools, and branch
context pointing to `docs/README.md`.

### 2. Stereo VU meters

Added horizontal stereo VU meters to the JUCE app window monitoring the first
two audio output channels from libpd.

- **`src/app/Source/StereoMeter.h`** — header-only component: green→yellow→red
  gradient bars with white peak hold markers, 30Hz timer with smart repaint.
- **`src/app/Source/FormulsEngine.h/cpp`** — added `std::array<std::atomic<float>,
  2> peakLevels` computed on the audio thread, zeroed on device stop.
- **`src/app/Source/MainComponent.cpp`** — meters placed between button row and
  address panel, same width as the address panel. Record button right-justified
  via `removeFromRight()`.
- **`src/app/Source/FormulsLookAndFeel.h`** — `meterHeight` constant, window
  height bumped 446→553.
- **`src/app/formuls.jucer`** — registered `StereoMeter.h`.

### 3. Sequencer modal fix

The `sequencer@{parent.variables.n}` modal in `src/gui/_main.json` was always
open on synth tabs. Two root causes found and fixed:

1. **Missing `--state` flag.** The JUCE launcher (`OpenStageControlProcess.cpp`)
   did not pass `--state _formuls-default.state` to O-S-C, unlike the old Python
   launcher. The state file sets `sequencer1:0` through `sequencer6:0`. Fixed by
   adding the `--state` argument when the file exists.

2. **`click: false` + empty `default`.** The modal had `click: false` (renders
   inline, always visible) and `default: ""` (no initial value). Changed to
   `click: true` (renders as a tappable button with closeable popup) and
   `default: "0"` (popup starts closed).

### 4. Screenshot tool

**`src/tools/screenshot-gui.py`** — Playwright/Chromium script that connects to
the running O-S-C server, finds all tabs in `_main.json`, clicks each visible
tab, and saves a PNG. Skips hidden tabs (`display: none`) and the RESET page.

- Prerequisites: `pip3 install playwright && python3 -m playwright install chromium`
- Default viewport: 2048x1536 (tablet-sized), customisable via `--width`/`--height`
- Output: `~/Desktop/formuls-gui/` (customisable via `-o`)

**Take Screenshot button** added to the JUCE app window, right-justified above
the Record button. Enabled only while the engine is running. Opens a directory
chooser dialog (default: `~/Desktop/formuls-gui/`), then launches
`screenshot-gui.py` via `juce::ChildProcess` with the chosen `-o` path. The
script is found by walking up from the resource root to locate `src/tools/` in
the repo, since `tools/` is not copied into the app bundle.

### 5. MODULEPATH bug fix

`src/app/formuls.jucer` had `../../../../../JUCE/modules` (5 levels up →
`/Users/JUCE/modules`). Fixed to `../../../../JUCE/modules` (4 levels up →
correct `~/JUCE/modules`). Pre-existing bug, surfaced during the VU meters build.

### Session cost and energy

| Metric | Value |
|---|---|
| **Cost** | $0.33 (as reported by MiMoCode session meter) |
| **Energy** | ~0.22 kWh (~790 kJ) estimated for inference compute; negligible local CPU for builds |

---

## 5 September 2026 (later) — repeater and flooper refactor in ffx.lib

Review and refactor of two audio effects in `src/faust/ffx.lib`. One commit,
`07a1248`, pushed to `juce-port`.

### Commit

`07a1248` — `faust: refactor repeater and flooper in ffx.lib`

### Repeater (lines 257–305)

**Bug fixes:**
- Right channel beat divisions were beat *multiples* (1, 2, 4, 8, 16), not
  subdivisions. Both channels now use divisors (4, 5, 6, 8, 10, 12, 16).
- Slider range was 1–5, leaving voices 6–7 unreachable (dead code). Now 1–7.
- Asymmetric voice count (7 left, 5 right) — now balanced at 7 per channel.
- `de.sdelay` max size was hardcoded 96000 samples (2s at 48kHz). Now derived
  from sample rate: `int(ba.sec2samp(60.0) * 16)`.
- Integer division `tempo/(d)` truncated at edge BPMs. Now `float(tempo) / d`.

**Refactor:**
- Unified `delayvoice(cap, cnt, sel, i, d, x)` replaces separate `delayvoicel`
  and `delayvoicer`. Single point of change for voice logic.

**Note:** `par(i, N, fn)` was tried but breaks when `fn` uses `~` (feedback
operator) with signal parameters — the feedback loop doesn't correctly route
parameterised signals. Explicit comma-separated parallel composition was used
instead.

### Flooper (lines 393–439)

**Bug fixes:**
- Right channel `rwtable` initial value was 0.1, not 0.0 — DC offset before any
  recording.
- `floopertablesize` was hardcoded 3840002 (80s at 48kHz). Now
  `int(ma.SR * 80) + 2`, safe at any sample rate.
- `speed2` was an exact duplicate of `speed` (both `hslider(...) : si.smoo`).
  Removed; `speed` used throughout.
- Sample dropout was muting by zeroing `readindex`, which read the empty guard
  sample. Now applied as amplitude multiplication after the table read.
- Cosine grain envelope replaced with parabolic window `env = 1 - (2p-1)²`
  where `p = 2*phase - 1`. Both close to zero at grain boundaries (first version
  `1 - phase²` did not close at the end, causing clicks — fixed during testing).

### Shared helper

`exp27 = pow(2.7)` added at file top. Used by djfilter (2 sites) and repeater
level. `ba.tabulate` was tried for a lookup table but doesn't compose in signal
chains — `rdtable`'s internal `_` passthrough creates extra inputs when the
helper is used inside `with` blocks or `*(...)`. `pow(2.7)` is ~15 cycles per
call, negligible at audio rates.

### Session cost and energy

| Metric | Value |
|---|---|
| **Cost** | TBD |
| **Energy** | TBD |

---

## 6 September 2026 (early) — preset save/load for synth parameters

Added Save Preset and Load Preset buttons to the JUCE app window. Branch
`juce-port-dev` (not yet merged to `juce-port`).

### Architecture

Parameters flow from the O-S-C touchscreen GUI to the Pd patch via OSC over
UDP (port 9000). The JUCE app never touches synth parameters directly — it
only handles audio device management, libpd lifecycle, and the `formuls-quit`
signal.

O-S-C exposes a remote control API including `/STATE/SAVE path.state` (writes
all widget values as JSON to disk) and `/STATE/OPEN path.state` (reads a state
file, updates all GUI widgets, and forwards values to Pd). The preset system
sends these two commands as raw OSC over UDP to `127.0.0.1:9001`.

### Changes

**`src/app/Source/FormulsLookAndFeel.h`** — added `presetButtonWidth` (100px)
and `presetButtonHeight` (28px) style constants.

**`src/app/Source/MainComponent.h`** — added `savePresetButton`,
`loadPresetButton`, file choosers, and `sendOscToOsc()` helper.

**`src/app/Source/MainComponent.cpp`**:
- Buttons placed in the top row alongside Take Screenshot (left-aligned, same
  28px height).
- Save: opens a file dialog defaulting to `~/Documents/formuls/presets/`, then
  sends `/STATE/SAVE <path>` to O-S-C.
- Load: opens a file browser in the same directory, filters for `.state` files,
  then sends `/STATE/OPEN <path>` to O-S-C.
- `sendOscToOsc()` hand-constructs an OSC message (address + `,s` type tag +
  string argument, null-terminated and 4-byte padded) and sends it as UDP via
  `juce::DatagramSocket`. No `juce_osc` module dependency needed — only
  `juce_core` is used.
- Buttons are enabled only while the engine is running.

### Key files

| File | Role |
|---|---|
| `src/app/Source/MainComponent.cpp` | UI setup, layout, preset save/load logic, OSC helper |
| `src/app/Source/MainComponent.h` | Member declarations for buttons, choosers, methods |
| `src/app/Source/FormulsLookAndFeel.h` | Style constants for preset button dimensions |

### Known issue

When running from the Xcode build directory (`Builds/MacOSX/build/Release/`),
the app crashes on first browser connection to O-S-C. This is a pre-existing
Pd stack overflow in the audio thread (`pd_typedmess` → `outlet_anything` →
`outlet_list` → `sys_domicrosleep` hitting the stack guard page), not related
to the preset changes. The same crash occurs with the old app. The full
`build-macOS.sh` build produces a working `.app` bundle.

---

## 6 September 2026 — build path fix, OSC routing investigation

Session on `juce-port`. Build fix committed; OSC routing diagnosed but not yet fixed.

### Commit

`319c110` — `build: set JUCE module path dynamically before Projucer resave`

### 1. Build: JUCE module path fix

`build-macOS.sh` failed on fresh checkouts at different directory depths because
`formuls.jucer` contains hardcoded relative `MODULEPATH` entries
(`../../../../JUCE/modules`) that only resolve when the repo sits exactly two
levels below home.

Fix: before `--resave`, the build script now derives the absolute JUCE modules
path from the Projucer binary location (4 `dirname` calls from
`Projucer.app/Contents/MacOS/Projucer` to the JUCE root), then uses `sed` to
rewrite every `path="...JUCE/modules"` attribute in `formuls.jucer` to the
absolute path. Projucer's `--set-global-search-path` was tried first but does
not override per-project MODULEPATH entries in the `.jucer` file.

Verified: fresh `git clone` to `/tmp`, `./build-macOS.sh` succeeds.

### 2. OSC routing investigation — **RETRACTED, see 6 September (audit)**

> **This diagnosis was wrong.** Both "defects" were counting errors, not faults
> in the patch. `OPEN_STAGE_CONTROL_RECEIVE_` routes correctly and always has;
> nothing here needs fixing. The original text is struck through rather than
> deleted so the mistake stays legible.

~~The `OPEN_STAGE_CONTROL_RECEIVE_` subpatch in `_main.pd` at commit `664cf31`
has two pre-existing defects that prevent GUI parameter changes from reaching
the Pd backend:~~

- ~~**Broken data path.** Connection `#X connect 1 0 22 0` references object 22,
  which does not exist in the subpatch (only objects 0-21).~~ Object 22 does
  exist: it is `route pd GET oscmonitor testtone`, and the subpatch has 25
  objects (0-24). The connection is valid.
- ~~**`listen 9000` never triggered.**~~ It is triggered: `#X connect 2 0 14 0`
  wires `loadbang` to `msg listen 9000`. Port 9000 opens normally.

Multiple approaches to add a startup gate (spigot, del 3000) were attempted but
reverted due to Pd's object numbering with `#X text` comment lines - text
objects ARE counted for connection indices, which shifted all references after
the comment at line 46. The `juce-port` branch was reset to `664cf31`.

The irony is exact: the sentence above states the very rule the diagnosis broke.
`#X text` records *are* counted, which is precisely why object 22 exists. The
lesson to carry forward is not the rule (it was already written down) but the
method - **count objects with a parser, never by eye**, and check the claim
against the whole file before acting on it.

### Session cost and energy

| Metric | Value |
|---|---|
| **Cost** | TBD |
| **Energy** | TBD |

---

## 6 September 2026 (later) - codebase audit, repeater sizing regression

Read-only audit of the whole tree, then one fix. On `juce-port`.

### Fixed

**`faust: size repeater delay lines per voice, not 64x over`.** `f_repeater~`
was allocating **28.0 GiB**. `ffx.lib`'s `maxsamp` read

    maxsamp = int(ba.sec2samp(60.0) * 16);  // largest delay: 1 BPM, division 16

but the delay a voice asks for is `tempo / d`, so the longest is
`sec2samp(60) / 4` - the factor should have been `/ 4`, not `* 16`. 64x over,
which faust then rounds up to 2^28 samples per line across 28 lines. The
comment describing the slider was right; the arithmetic did the opposite.

Introduced by `07a1248` (the 27 January refactor), where it replaced a
hardcoded `96000`. Pre-refactor the struct was ~12.6 MB, so this was a live
regression: `new mydsp` either fails outright or faults in 28 GiB on
`instanceClear`. The repeater has been unusable in any build from that commit
onward.

Now `maxsamp(d)` sizes each voice from its own divisor, and `minbpm = 1` is a
named constant feeding **both** the `hslider` floor and the sizing expression,
so the two cannot drift apart again - which is what made the bug possible.

| | `sizeof(mydsp)` | delay lines |
|---|---|---|
| before | 30,064,772,396 B (28.00 GiB) | 28 x 2^28 |
| after | 268,436,804 B (256.00 MiB) | 8 x 2^22, 12 x 2^21, 8 x 2^20 |

112x smaller. Verified by compiling with the build's own flags
(`faust -vec -lv 0 -vs 4`) and summing the generated `mydsp` struct, before and
after. The three line sizes account for all 28 lines exactly: divisors 4-5 land
on 2^22, 6-10 on 2^21, 12-16 on 2^20, x4 for two channels x two ensembles.
Delay *times* are untouched, so there is no audible change.

### Worth carrying forward

- **Faust sizes every `ba.sec2samp` table for 192 kHz.** `platform.lib:54`:
  `SR = min(192000.0, max(1.0, ...))`. That is why the repeater is 256 MiB and
  not the 64 MiB the arithmetic suggests at 48 kHz. Any table sized in seconds
  carries 4x headroom over the app's 48 kHz default, whatever rate it runs at.
- **Two levers remain on that 256 MiB, both behaviour-changing, both deliberate
  choices rather than bugs.** Raising `minbpm` to 20 gives 13.0 MiB (about the
  pre-refactor footprint), 30 gives 8.0 MiB; below the floor the longest repeats
  truncate. Clamping the SR assumption to the app's 96 kHz ceiling halves it
  again, at the cost of truncating on a device that opens at 192 kHz. Left
  alone: narrowing the BPM range is a decision about the instrument.

### Also fixed: the build scripts (`68fd729`, `9a3330a`)

Three defects, all invisible in `git status` because the files involved are
gitignored.

- **A stale GUI was being shipped.** `cp -r src/gui build/gui` ran without
  clearing `build/` first, while `src/gui/open-stage-control/` sat there as a
  15 MB leftover from an earlier run. The fresh download then landed *inside*
  the stale tree, so `brand-osc.sh` read the old already-branded `index.html`,
  took its "already branded; leaving it alone" path and exited 0 - the build
  looked clean and shipped the old GUI. Now `build/` is removed first and only
  the two files the app actually reads are copied (`OpenStageControlProcess.cpp`
  reads exactly four things from `gui/`: those two plus `node` and
  `open-stage-control`, both of which the download steps provide).
- **Downloads landed in the source tree.** Both scripts `cd`'d to `src/gui` to
  wget and unpack, which is how the stale copies got there. They now unpack in
  `build/`.
- **The macOS build left `formuls.jucer` dirty** with a machine-specific
  absolute `MODULEPATH`, one `git commit -a` from being baked in. Now backed
  up, rewritten, resaved and restored, with a `trap` so the restore happens
  even when a later step fails under `set -e`.
- `src/gui/node` is now gitignored - the bare name was not covered by
  `src/gui/node-v*`, so a 105 MB binary sat untracked.
- **`build-linux.sh` never received `319c110` at all** and still had the
  original MODULEPATH bug. Ported, and **marked UNTESTED in the script**: no
  Linux toolchain here. Two deliberate differences from macOS - a temp-file
  rewrite instead of `sed -i` (BSD and GNU disagree about that flag;
  `brand-osc.sh` already avoids it and says why), and an upward search for
  `modules/juce_core` instead of counting dirnames, because the Linux
  Projucer's depth depends on how it was built.

Verified in a sandbox mirroring the layout: the old staging reproduces the
nesting and the `brand-osc.sh` no-op; the new staging leaves the package
unnested and `brand-osc.sh` brands it for real. The `.jucer` save/restore was
exercised on the success path and on a genuine `set -e` abort, on both scripts.

### Also fixed: the ungated debug `[print]` (`b095838`)

`[r o-s-c-messages] -> [route multixy_1] -> [f.util.multitouchdebounce] ->
[print]` in `OPEN_STAGE_CONTROL_RECEIVE_` had no gate, so under libpd every
frame of every multi-touch drag reached `juce::Logger`. Removed, and the
canvas's connect block renumbered: object 21 goes, and the three objects after
it shift from 22/23/24 to 21/22/23.

**The other bare `[print]`, in `O-S-C_&_FORMULS_SEND_______`, was deliberately
left.** It sits behind a `[spigot]` whose toggle inits to 0 and is re-closed by
a `[del 1000]` - an off-by-default diagnostic, not a leftover probe. Worth
knowing before anyone greps for `#X obj .* print;` and removes both.

Method, given the renumbering trap: a before/after dump resolving every
connection to its source and destination **objects** rather than indices, which
came out identical apart from the removed link; then loading the patch in Pd
0.56-2 before and after, with byte-identical console output and no creation or
connection errors. The `netreceive: Address already in use` lines present in
both runs are a running formuls app holding 9000/9009 - which incidentally
confirms that `listen 9000` does fire, as the retraction above says.

### Deliberately kept: `flooper` and `ott`

Both are unreachable from `fx`, `formuls.dsp`, `f_reverb.dsp` and
`f_repeater.dsp` - confirmed, not assumed: zero occurrences in the generated
C++. So the 27 January flooper rework does not affect the shipped instrument.

**They stay. Do not remove them** - decided on request, 6 September 2026. Not a
pending cleanup and not to be re-proposed; if a future session lists them as
dead code, that is this note's cue, not a new finding.

What is worth knowing *if* either is ever wired into the chain: two divisions in
`flooper` produce NaN, which would poison the output for the rest of the
session.

- `readindex : %(D)` takes its modulo from an `si.smoo`'d value whose one-pole
  starts at 0, and `fmod(x, 0)` is NaN.
- `phase = countmaster / (samplelength * speed)` divides by zero whenever
  `samplelength` truncates to 0 - reachable at `duration` 1024 with `speed` 20
  on a short take.

Neither can fire while the functions are unreachable. They are recorded here so
that wiring `flooper` up starts from a known list rather than from a debugging
session.

### Also fixed: the three JUCE-side items (`b7c7431`)

- **`StereoMeter::paint` drew one `drawVerticalLine` per pixel** - about 1000
  calls per frame at 30 Hz across the two bars. Now one `ColourGradient` fill
  per bar. The gradient spans the **full** bar rather than the filled part, so a
  colour stays pinned to its level as the bar moves.
- **`screenshotClicked` captured raw `this`** alongside its `SafePointer` and
  used the raw one - safe only because the null check happened to run first.
  Now the `SafePointer` alone. It also guards re-entry:
  `juce::ChildProcess::~ChildProcess()` is empty and `ActiveProcess`'s
  destructor never `waitpid()`s, so replacing a live one left a zombie *and* put
  two Playwright runs on the GUI at once.
- **`populateDeviceList` offered names from every `AudioIODeviceType`** while
  `AudioDeviceManager` resolves a name against the current type only - and with
  `selectDefaultDeviceOnFailure`, a name from another type would quietly open
  the default device and still report "Running." Names are now index-aligned
  with the type that reported them, and `FormulsEngine::start` takes the type
  and selects it before `initialise()`.

Verified: the whole app builds clean (`xcodebuild` Release, arm64, no new
warnings). The meter was **pixel-compared**, not assumed - both implementations
rendered into `juce::Image`s at 101 levels, worst per-channel difference 3/255,
mean 0.54, anchor colours exact; the residue is JUCE's gradient lookup table
quantising the ramp plus pixel-centre vs left-edge sampling. The device
enumeration was checked to be behaviour-preserving: old and new produce an
identical name list, index-aligned, non-empty type for every entry.

**Not verified:** the multi-type device path itself. macOS has CoreAudio alone,
so the ALSA/JACK case that fix exists for is untested. Same for the screenshot
re-entry guard, which needs a running GUI.

### Investigated, unresolved: `error: /: no method for 'undefined'`

Seen once in the rebuilt app's log, shortly after a browser connected to the
GUI. A `[/ ]` object received the **symbol** `undefined`.

**It is not from this session's changes.** Demonstrated rather than argued: the
app was rebuilt with its own `FORMULS_AUTOSTART_TEST` hook so it could run
headlessly, then **two real app bundles were built differing only in
`_main.pd`** - one at `ce2763b` (pre-session), one at HEAD - and each was driven
through the same scripted 7-tab run with `src/tools/screenshot-gui.py`. Both
engines started on CoreAudio at 48 kHz with the GUI live. Zero occurrences in
either, and the two logs are **identical line for line**.

Corroborated structurally: a `[print]` has no outlets, so deleting one cannot
change what any `[/ ]` receives, and every connection was verified to resolve to
the same source and destination objects. Nothing else on that path moved either
- `_main.json`, `_formuls-default.state` and every control abstraction have zero
commits this session, and o-s-c is pinned to the same 1.31.0 before and after.

**But it could not be reproduced at all** - four controlled runs (headless Pd
with DSP off and on, real app x2). So it cannot be called *pre-existing* on
evidence; the accurate claim is the narrower **"not attributable to this
session"**. Whatever triggers it, a scripted tab sweep does not.

**Likely mechanism, not confirmed.** `_main.json` has **652 widgets with an
empty `default`**. An o-s-c widget holding no value serialises as JavaScript
`undefined` and that string reaches Pd, so any `[/ ]` fed by one of those
addresses throws exactly this. The 5 September session hit the same class of bug
from the other side - the sequencer modal's `default: ""` - which is why
`--state` and `default: "0"` were added.

**To settle it:** next time it appears, note which widget was being touched. One
widget name turns this from a hunt into a one-line fix.

Two loose threads from the same investigation:

- With DSP enabled, one run produced `error: oscparse: no method for 'fxsend6'`
  **30 times**; it did not recur in later runs. Timing- or state-dependent,
  unexplained.
- The previously shipped bundles contained the **stale** o-s-c tree, since
  deleted and therefore undiffable. If client behaviour ever differed, it
  differed in the *old* builds - the current one ships a clean fresh 1.31.0.

**Method worth reusing.** Two app bundles identical but for one file, driven by
`screenshot-gui.py` and diffed on their console output, isolates a single
variable in the *real* runtime rather than a headless approximation. The
`FORMULS_AUTOSTART_TEST` define is what makes it scriptable:

    xcodebuild -project src/app/Builds/MacOSX/formuls.xcodeproj \
      -configuration Release ARCHS=$(uname -m) ONLY_ACTIVE_ARCH=YES \
      GCC_PREPROCESSOR_DEFINITIONS='$(inherited) FORMULS_AUTOSTART_TEST=1'

Note that `build-macOS.sh` deletes `libpd.dylib` in its cleanup, so a bare
`xcodebuild` after a full build fails at link with `ld: library 'pd' not found`
until libpd is rebuilt.

### Found, not fixed

- Six abstractions are never instantiated: `f.util.floatint`,
  `f.util.matrixunpack`, `f.util.message`, `f.util.seqwriteparse`,
  `f.util.xylfoparse`, `f.util.xywidgetparse`.
- `libpd.dylib` builds for a newer macOS than the app's 11.0 deployment target,
  so every link warns. Pre-existing, harmless, not investigated.

### Checked clean

All 41 patches in `src/pd/` parsed for dangling connections - **none**. All
`s~`/`r~`, `throw~`/`catch~` pairs resolve. All three `.dsp` files compile.
`_main.json` parses. `check-reset-coverage.py`: all 36 parameters covered.
`sequencer0`-`sequencer6` present in `_formuls-default.state`. Every Python
tool byte-compiles.

### Commits

Eleven, `c15ae51..811ef27`, pushed to `juce-port`. Five code, six docs.

`c15ae51` - `faust: size repeater delay lines per voice, not 64x over`
`2e7dd9d` - `docs: retract the OSC routing diagnosis, add the audit summary`
`68fd729` - `build: stop shipping a stale GUI, stop dirtying formuls.jucer`
`9a3330a` - `build: port the MODULEPATH fix to build-linux.sh (UNTESTED on Linux)`
`5f1000c` - `docs: record the build script fixes in the audit entry`
`b095838` - `pd: remove the ungated debug [print] from OPEN_STAGE_CONTROL_RECEIVE_`
`892c9cc` - `docs: record the [print] removal, and why the other one stays`
`b671807` - `docs: record flooper and ott as a deliberate keep, not a cleanup`
`b7c7431` - `gui: gradient VU meter, safer screenshot lambda, device type selection`
`1981656` - `docs: record the three JUCE-side fixes`
`811ef27` - `docs: record the 'undefined' error investigation`

### End-to-end verification

The app was rebuilt with `./build-macOS.sh` **twice** and run. Both build-script
fixes held on real runs, not just in the sandbox: `git status` came back clean
(the `.jucer` trap restored it), `build/` was removed by the cleanup, and
`src/gui` kept only its two source files with no downloads left behind.

The repeater fix was confirmed on the shipped artefact and then in the live
instrument: `f_repeater~` instantiates, the patch peaks at **419 MB** loaded
headlessly, and the running app sits at **466 MB** resident with audio going -
where the previous build needed 28 GiB for that one object. Capture was
confirmed working by hand. Clean startup and clean shutdown
(`Open Stage Control stopped` / `formuls engine stopped`, no orphaned node).

One long-standing benign error across every run, before and after:
`netsend: already connected`.

### Session cost and energy

| Metric | Value |
|---|---|
| **Cost** | **$30.88** (measured) |
| **Energy - inference** | ~0.2-0.7 kWh (**order-of-magnitude estimate**) |
| **Energy - local compute** | ~4 Wh (measured build time x assumed SoC draw) |
| **Average power** | ~100-300 W over the 149-minute session |

**Cost is measured, not estimated.** Token counts come from this session's own
transcript (`~/.claude/projects/<project>/<session>.jsonl`), deduplicated by
message id - 150 assistant messages are logged twice with byte-identical usage
payloads, so summing the raw records **double-counts and gives $61.69**. Dedupe
by `message.id` first.

| | tokens | rate /MTok | cost |
|---|---:|---:|---:|
| input | 442 | $5.00 | $0.00 |
| cache write | 320,640 | $6.25 | $2.00 |
| cache read | 48,907,535 | $0.50 | $24.45 |
| output | 176,880 | $25.00 | $4.42 |
| | | **total** | **$30.88** |

221 assistant turns on `claude-opus-5`. **Cache reads are 79% of the bill** -
49M tokens of context re-read across the session. That is the number to watch:
output was only 14%.

**Energy figures are far weaker than the cost figure and should not be quoted as
measurements.** Local compute is defensible - ~250 s of measured build wall-clock
(two full `build-macOS.sh` runs, five `xcodebuild` invocations, two libpd
builds, faust externals) plus test compiles, at an assumed ~30 W sustained
multicore draw on an Apple M5. The inference figure is not measurable
client-side and no per-token energy number is published for this model; the
range above applies a generic frontier-model-inference figure to 221 requests
dominated by ~49M tokens of prefill. Treat it as an order of magnitude, not a
result. It also uses a different method from the 5 September entry's estimate,
so the two are **not comparable**.

*(Note on units: watts measure power, kWh measure energy. Energy consumed is the
kWh rows; the average-power row is the watts equivalent over the session.)*

---

## 7 September 2026 — merges to `main`, preset review, three window changes

Session across `main` and `juce-port-dev`. Two merges, a measured review of the
preset work, the fixes that came out of it, and three changes to the window.

### Merged `juce-port` into `main` (aab5e4b)

The branches looked badly diverged — 65 ahead, 5 behind — but the divergence was
cosmetic. `diff(merge-base, origin/main)` is **empty**: `main` contributed no
content, and two of its five commits (`1be83bc`, `2c95a92`) are duplicates of
the merge base itself, left by a cherry-pick or rebase. The merge result tree is
**byte-identical to `juce-port`** (`0edfa84`), so nothing from `main` was
dropped. A merge commit was required regardless; `--ff-only` cannot apply while
`main` holds commits of its own, duplicates or not. 90 files, +8,338 / -14,946.

### Merged `main` into `juce-port-dev` (093c4a5)

One conflict, in this file — both branches had appended entries. Both kept, in
date order. `MainComponent.cpp` and `.h` auto-merged, leaving the preset work as
the only source difference from `main`.

### What the preset buttons actually do — measured against o-s-c 1.31.0

Run headlessly with the bundled node, driven with hand-built OSC datagrams, and
watched on udp 9000 with a listener standing in for Pd.

**They are executed by the connected browsers, not by the server.** The docs say
so ("interpreted by each client connected to the server") and it is literal:

| | `/STATE/SAVE` |
|---|---|
| no browser open | **no file, no log line, nothing** |
| one browser open | 223,555-byte file, `(INFO) State file saved in <path>` |

`/STATE/OPEN` on a missing path is silent in the server log *and* the browser
console. `/STATE/GET`, which would be the tidy way to ask o-s-c for state and
write the file ourselves, **returned nothing** — tried against an arbitrary
listener and against the declared `--send` target, with a client confirmed
connected. Do not build on it without more digging.

Two things the original commit got right, confirmed rather than assumed: the
hand-rolled OSC padding (a byte-identical replica was accepted), and port 9001 —
o-s-c's `--osc-port` **defaults to `--port`**, per the binary's own `--help`.

**A load fires ~8,900 messages at Pd in 1.22 s.** Measured on the wire: 8,927
packets, 7,036 inside the first second, 6,599 unique addresses, some repeated
37×. `_main.json` holds 881 widgets and 420 ids, expanded by its 67 `clone`
widgets. Worth connecting to the crash this file already records under the
6 September (early) entry — "on first browser connection … `pd_typedmess` →
`outlet_anything` → `outlet_list` … stack guard page". A first browser
connection is the same mass broadcast `/STATE/OPEN` triggers, so Load Preset may
well inherit that crash rather than be innocent of it. **Untested.**

**A "preset" is the whole GUI, not a sound.** 7,417 keys, 223 kB — 2,861 of them
matching transport/sequencer/record patterns, including `bpm`, `seqon*`,
`mute*` and `recordglobal`. Loading one mid-performance yanks the tempo, the
mutes, which sequencers are running and the record button.

### Fixed: the status line told the truth about none of this (e14187e)

Both buttons reported success unconditionally. Saving now records the target's
modification time, sends, and polls 200 ms × 15 for a file newer than that —
which catches the no-browser case and a failed write with one mechanism.
Loading checks the file exists and parses as a JSON object first, then says
**"sent to the GUI"** rather than "loaded", because a load leaves nothing behind
to check. `sendOscToOsc` now returns whether the datagram actually went out.

Also from the review of `9cd9e00`: dropped the raw `this` from both chooser
lambdas (the pattern `b7c7431` had removed from `screenshotClicked`, which the
merge had put back alongside it); a re-entry guard, since replacing a chooser
while its dialog is open destroys a live one; a confirmation prompt for the one
overwrite the file dialog's own warning cannot cover — where `.state` is
appended *after* the dialog closed, so the warning was about a different file;
and `updateRecordButton` renamed to `updateButtonStates`, which is what it had
quietly become.

**The overwrite prompt contained an inverted-button bug of its own, caught by
reading JUCE rather than by testing.** `AlertWindow::showAsync` documents the
callback as receiving "the index of the button that was clicked". That holds
only on the native path, and JUCE does not take it unless native alert windows
are switched on — they are off by default. `LookAndFeel_V2::createAlertWindow`
numbers a two-button box **first = 1, second = 0**. `Replace` and `Cancel` would
have been swapped, so Cancel would have overwritten the file. Now routed through
`NativeMessageBox::showAsync`, which is unconditionally
`ResultCodeMappingMode::plainIndex`.

### Window changes (da52815)

**The audio output box opens on the system default.** `populateDeviceList` asks
the first device type that offers one for its default index and selects that
row; if none can be identified the box keeps its old empty placeholder.

**Save Preset / Load Preset / Take Screenshot moved into a column above the
record button**, sharing `recordButtonWidth` so all four right-align by
construction rather than by three width constants that happened to add up. The
address panel fills what is left, so it absorbed the extra height and the window
stayed at 553.

**The VU meters gained L and R labels.** The gutter moves the bars right, which
the peak-hold line did not allow for — it computed an absolute x from a bar that
used to start at 0, so every peak would have been drawn 18 px left of its level.
Now offset by `bar.getX()`. The gradient and fill were already written against
the bar's own coordinates.

The `FORMULS_AUTOSTART_TEST` hook no longer forces device 1; it falls back to
that only when nothing is selected, so the test path exercises the same default
a user gets. All four autostart marker strings confirmed absent from the release
binary.

### Verified, and not

Verified: the merge trees, by hash. The o-s-c behaviour above, by running it.
`juce::JSON` accepts real `.state` files (7,417 keys, matching an independent
strict-JSON count) and rejects a non-preset file and a missing one — checked
with a small `juce_core` harness, since that gate decides whether loading works
at all. The window itself, from a snapshot of the running app: the box reads
*MacBook Pro Speakers*, which `system_profiler` independently reports as
`Default Output Device: Yes`; the four buttons line up; the labels are in place.
Clean compile throughout, no new warnings.

**Not verified: every interactive path.** The file dialogs and the overwrite
prompt were never clicked — driving native macOS panels needs accessibility
permission this session did not have. So the poll chain, the three-second
timeout message and the Replace/Cancel wiring are reasoned and compile-checked
only, and that last one is exactly where the button indices were already found
inverted. The peak-hold offset was not seen under signal; the meters were idle.
Load Preset was never pointed at a running patch, so the crash hypothesis above
stands untested.

### Commits

`aab5e4b` merge `juce-port` into `main` · `093c4a5` merge `main` into
`juce-port-dev` · `e14187e` preset status honesty and the review tidy-up ·
`da52815` default output device, stacked buttons, meter labels.

All three branches level with `origin` at the end of the session.

### Session cost and energy

| Metric | Value |
|---|---|
| **Cost** | **$55.48** (measured, and still rising — see below) |
| **Energy — inference** | ~0.3–1.2 kWh (**order-of-magnitude estimate**) |
| **Energy — local compute** | ~3 Wh (measured build wall-clock × assumed SoC draw) |
| **Average power** | ~100–450 W over ~140–190 min of active time |

Cost is measured from this session's transcript, deduplicated by `message.id`.
As on 6 September, assistant messages are logged twice — **354 of 748 usage
records here** — so summing the raw records double-counts and gives **$106.43**.

The figure is a reading taken while the session was still running, so it
excludes the turns that wrote this entry: an entry that reports its own cost
cannot include the cost of reporting it. Expect the true total to land a dollar
or two higher.

| | tokens | rate /MTok | cost |
|---|---:|---:|---:|
| input | 788 | $5.00 | $0.00 |
| cache write | 1,044,316 | $6.25 | $6.53 |
| cache read | 81,912,221 | $0.50 | $40.96 |
| output | 319,838 | $25.00 | $8.00 |
| | | **total** | **$55.48** |

394 assistant turns on `claude-opus-5`. **Cache reads are 74% of the bill** —
81.9M tokens of context re-read, up from 49M on 6 September, against output of
only 14%. The wall-clock span is 1,114 minutes but includes an overnight break;
active time, summing inter-turn gaps capped at 2–5 minutes, is 139–187 min.

**The energy rows are estimates and should not be quoted as measurements.**
Local compute is the defensible half: a measured 20.9 s incremental app build
and 2.4 s `juce_core` test compile, across nine `xcodebuild` runs (two of them
full), one libpd build and five test compiles — roughly 300–400 s of build
wall-clock at an assumed ~30 W sustained multicore draw on an Apple M5. The
inference figure is not measurable client-side; it scales 6 September's generic
frontier-model figure by this session's prefill (82.9M tokens of cache read plus
cache write, against 49M) and inherits every weakness of it.

*(Note on units: watts measure power, kWh measure energy. Energy consumed is the
kWh rows; the average-power row is the watts equivalent over the active time.)*

---

## 9 September 2026 — the Open Stage Control server outliving the app

Two pieces of work: `juce-port` was merged into `main` (`aab5e4b`), and the
node process that survives the app was tracked down and fixed (`3dd18e9`).

### The merge

`main` and `juce-port` had diverged — 65 commits ahead, 5 behind — but the
divergence was cosmetic. `diff(merge-base, origin/main)` is **empty**: two of
main's five commits are duplicates of the merge base itself (`1be83bc` against
`7f37421`, same message), left by a cherry-pick or rebase. So `main`
contributed no content and nothing was dropped. The merge result tree is
byte-identical to `juce-port`'s (`0edfa84` both sides), which is also the
verification — that is the exact tree that had been built and run.

A merge commit was required; `--ff-only` cannot apply while `main` holds
commits of its own, duplicates or not.

### The bug

Reported as: the node process stays alive when formuls is stopped or quit, and
reopening then crashes.

Confirmed on the machine before changing anything. A server was still running
from an app that had exited the previous day:

    PID 57932  PPID 1  elapsed 22:08:08
      /Applications/formuls-0.3.0-beta.app/.../gui/node .../open-stage-control
      TCP *:9001 (LISTEN)

`ppid 1` means the parent died and the child was reparented to launchd. The
listening socket is the crash on reopen: the next server cannot bind 9001.

### What was actually broken — and what was not

The old and new code were built with the same test hook and driven through the
same scripted scenarios. **A clean quit was already working.**

| Path | before | after |
|---|---|---|
| Clean quit (Cmd-Q, close button) | server dies | server dies |
| Force-quit or crash (SIGKILL) | orphan, `ppid 1`, indefinitely | orphan, **swept at next launch** |

**Later the same day the crash itself was found** -- see the next entry. The
orphaned server was its aftermath, so this entry fixes a symptom. That does
not make the fix redundant (a stale server no longer blocks the next launch),
but the disease is one entry down.

This matters for expectations: the leak is the crash / force-quit route, not
the Stop button or a normal quit. It also fits the evidence — the orphan found
in the wild had lost its parent. Distinguishing the two cost one extra build
and is the difference between fixing the bug and merely appearing to.

### Fixed (`3dd18e9`)

**`killStrayServers()`.** Enumerates the machine's processes — `proc_listpids`
/ `proc_pidpath` / `KERN_PROCARGS2` on macOS, `/proc` on Linux, since JUCE has
no API for it — and kills servers left by an earlier run. Swept in
`MainComponent`'s constructor and again before every `start()`. A crash runs no
destructors, so cleanup inside the app can never cover it; the *next* launch
clearing up after the run that died is the only mechanism that works. **This is
the part that fixes the reported bug.**

**`stop()` no longer gates the kill on `isRunning()`.** JUCE implements that as
`waitpid(WNOHANG)` (`juce_SharedCode_posix.h`), and a `-1` return leaves the
status word at `0` — where `WIFEXITED(0)` is *true*. So it can answer "exited
cleanly" for a live process. Killing an already-dead pid is harmless, so the
gate only ever cost reliability. `stop()` now also waits for the process to
finish (which reaps it, so the sweep that follows does not spend its whole
timeout on our own zombie) and sends SIGTERM before SIGKILL, so o-s-c closes
its listening socket instead of leaving the kernel to reclaim the port.

Note that `juce::ChildProcess`'s destructor does **not** kill the child — it
closes pipe handles and nothing else. The old header comment claiming that
stopping "kills exactly the process this app started" was true only when
`stop()` both ran and fired.

### The deliberate narrowness of the sweep

`isStrayServer()` matches on the executable path of *this bundle's own* node
binary, never on the name `node`. A `ps` on this machine found unrelated
embedded node processes belonging to VS Code, Obsidian, Copilot and Claude —
the old Python front end's `killall node` would have taken all of them down.

The cost: a server left by a **different** formuls copy (an older bundle, or a
dev build) is not recognised and keeps port 9001. That was chosen knowingly —
it fails loudly (`start()` reports the bind failing) whereas killing the wrong
process fails silently. Widening it later is a two-line change; the comment in
the source says so.

### Verification

Full `./build-macOS.sh`, installed to `/Applications`, then tested against a
real orphan on the real port:

- orphan created on 9001 with `ppid 1` → app launched → **orphan gone, port
  free** → clean quit → **zero node processes from the bundle remaining**.
- A snapshot of every pid on the machine before and after shows no other
  casualties. The processes that did vanish were Spotlight `mdworker`s and two
  AudioToolbox sandbox helpers — transient system XPC services, the Spotlight
  burst triggered by copying 132 MB into `/Applications` moments earlier. They
  are unreachable by the sweep in any case: the predicate's first line rejects
  anything whose executable path is not the bundle's own node.
- The force-quit path was reproduced end to end: launch → `kill -9` the app →
  orphan with `ppid 1` → relaunch → swept.

Shipped bundle checked for the autostart test hook (absent) and the sweep code
(present); `git status` clean afterwards, so the `.jucer` trap held again.

### Found, not fixed

**`-undefined suppress is deprecated`, twelve times.** These come from the
`faust2puredata` external links (they begin at log line 6, before any JUCE
compilation). That flag is how Pd externals have always left Pd's symbols to be
resolved at load time, and Apple has it on a deprecation path — the day it is
removed, the externals stop building. Worth watching rather than acting on now.

**`building without multi-channel support; requires Pd 0.54 or later`.** Also
from `faust2puredata`. Harmless for formuls as it stands, but it quietly
constrains what a future patch can ask of these externals.

The pre-existing `libpd.dylib` deployment-target warning is still there, as
recorded in the 6 September entry.

---

## 9 September 2026 (later) — the crash behind the orphan: OSC on the audio thread

Reported as: launch formuls, start it, point a browser at 127.0.0.1:9001, the
GUI loads and the app quits. Fixed on branch `osc-refactor`, commit `f3c9c48`.
Not merged, not pushed. *(Later the same day: tested clean, merged to `main`,
branch deleted -- see the entry below.)*

### Not a mystery quit — a stack overflow

`~/Library/Logs/DiagnosticReports/` held **nine** crash reports going back to
6 September, every one the same:

    EXC_BAD_ACCESS (SIGBUS) - KERN_PROTECTION_FAILURE
    "Could not determine thread index for stack guard region"
    thread: com.apple.audio.IOThread.client
      pd_typedmess + 20        <- the function prologue
      outlet_anything + 192
      outlet_list + 192
      sys_domicrosleep + 352
      juce::AudioDeviceManager::audioDeviceIOCallbackInt
      CoreAudio HALC_ProxyIOContext::IOWorkLoop

The symbol names in the raw report are nearest-export guesses with huge
offsets; running them back through `atos` against the shipped
`libpd.dylib` gives the exact symbols above, and **offset 20 is the tell**.
That is `pd_typedmess`'s prologue -- the first instruction that moves the
stack pointer. The function is not crashing on a bad pointer, it is failing
to *have* a frame. Stack exhaustion.

**The Sep 8 crash is timestamped 19:05:29. The orphaned node found in the
previous entry started at 19:05:13.** The app started, launched the GUI
server, and died on GUI connect sixteen seconds later. The lingering-node
report was this crash's aftermath.

### Why it happens (source, not inference)

Two facts, both read out of the vendored sources rather than guessed:

**libpd services sockets from inside the audio callback.** The `PROCESS`
macro (`z_libpd.c:185`) -- which *is* the audio callback -- calls
`sys_pollgui()`, which calls `sys_domicrosleep(0)` (`s_inter.c:1088`), which
`select()`s over every registered fd and runs each handler inline. So
`[netreceive]`, `[oscparse]` and the whole message dispatch they set off ran
on the CoreAudio IO thread, which has a few hundred KB of stack rather than
the 8 MB Pd normally gets. The app's own audio callback is not implicated --
its buffers are heap `std::vector`s.

**`oscparse` allocates its parse buffer on that stack** (`x_misc.c`):

    outv = (t_atom *)alloca(outc * sizeof(t_atom));

sized by the incoming packet -- for a blob, roughly one 16-byte atom per
byte of payload -- and a bundle is parsed by *recursing per element*, with
every element's `alloca` still held when the next one runs.

Open Stage Control sends its entire state as a bundle when a **fresh** client
connects. James noticed independently that a run where the browser already had
the page open did not crash: a reconnect skips the state sync, so no big
bundle. That observation is the behavioural fingerprint of this mechanism.

Note also `STACKITER 1000` (`m_obj.c:359`), Pd's message-recursion guard. It
is sized for an 8 MB thread; on the audio thread the stack is gone long
before it ever fires.

### Fixed (`f3c9c48`)

OSC ingress moves into the app, in a new `OscBridge` (`src/app/Source/`):

- `juce::OSCReceiver` parses on its own thread, onto the heap.
- Its listener is a `MessageLoopCallback` one, so messages arrive on the
  **message thread**.
- `PdBase::finishMessage` reaches `libpd_message()`, which takes `sys_lock()`
  *itself* and then runs `pd_typedmess()` on the calling thread. Dispatch
  therefore happens on the message thread's full-size stack while the audio
  thread does nothing but audio. (Adding a lock around it would have
  deadlocked -- `sys_lock` is not recursive. Worth checking before writing
  any code that sends into libpd.)
- `_main.pd` is fed at exactly the point `[list trim]` used to feed, through a
  new `[r formuls-osc-in]` into the same `[route pd GET oscmonitor testtone]`,
  so nothing downstream changed. The `loadbang -> "listen 9000"` connection is
  removed, so `[netreceive -u -b]` never binds.
- `juce_osc` added to `formuls.jucer` (module + a `MODULEPATH` per exporter)
  along with the two new files.

The address mapping reproduces `[oscparse] -> [list trim]` exactly: the first
path component becomes the message selector, later path components become
leading symbol arguments, then the OSC arguments, with all integer types
collapsed to float. Blobs are dropped rather than expanded to one atom per
byte -- that expansion is precisely what made the old path dangerous.

### Verified

The patch edit was made with a parser, not by eye (`#X text` records occupy
connection indices): 24 objects before, 26 after, connection count unchanged
at 20 -- one removed, one added -- with `24:0 -> 21:0` present and
`2:0 -> 14:0` gone.

End to end, with a real browser against a build identical to the shipped one
apart from the autostart define:

    OSC bridge listening on udp 9000
    OSC bridge stopped after 10458 message(s)     <- one connect, no crash
    quit requested by the Pd patch                <- /pd travelled the chain

The second line is the real test: an OSC `/pd` message went bridge ->
`[r formuls-osc-in]` -> `[route]` -> `[del 500]` -> `formuls-quit` and quit
the app, which exercises every link. Patch loads with zero creation failures.

**What was not verified.** The original crash could never be reproduced on
demand -- six GUI loads before the fix across 2- and 14-channel
configurations, no failure. A synthetic OSC bundle did not work either: the
OS caps UDP datagrams around 9 KB, and hand-built packets were rejected by
`oscparse` as malformed. So this rests on the source-level mechanism plus
nine identical crash reports, **not** on a before/after crash triggered here.
Confirmation has to come from the machine that reproduces it reliably.

### Now reproducible: the `undefined` error

`pd: error: /: no method for 'undefined'` appeared during the GUI state sync
-- the item left open in the 6 September entry, whose note asked for someone
to catch it in the act. It is a `[/ ]` object receiving the symbol
`undefined`, consistent with that entry's hypothesis about widgets carrying an
empty `default` which Open Stage Control serialises as the string
`"undefined"`. Every GUI message now passes through one function
(`OscBridge::forward`), so logging the offending address is a few lines
whenever it is worth chasing.

### Still on the audio thread

*(Resolved later the same day -- both netreceives are gone. See the entry
below.)*

`_main.pd` keeps a second `[netreceive -u]` on udp **9009** (FUDI, not OSC)
feeding `MOD_RECEIVE_`. Nothing in the shipped GUI sends to it -- `_main.json`
has no reference to 9009 -- so it never dispatches, but it is still polled
from the audio callback and carries the same structural risk if anything ever
did. Moving it needs a FUDI parser, which is why it was left.

---

## 9 September 2026 (later still) — closing out the OSC refactor

Three follow-up commits on `osc-refactor`, then the branch was merged into
`main` and deleted. `main` is at `8062dd3`.

### The netreceives came out of the patch

The bridge made the patch's own listeners redundant, and both were removed by
hand in Pd:

- **udp 9000 (OSC)** — superseded by `OscBridge`. `[r formuls-osc-in]` is the
  only way OSC now enters the patch.
- **udp 9009 (FUDI)** — this was the item the previous entry left open as
  "still on the audio thread". It turned out to be simpler than feared. No
  FUDI parser was needed, because the traffic never had to leave the process
  in the first place.

That second one is the interesting half. `MOD_RECEIVE_` was fed by a
`[netreceive -u]` on 9009, and elsewhere in `_main.pd` a `[netsend -u]` did
`connect 127.0.0.1 9009` on loadbang and pushed `m-val` into it. The extmod
values were making a full round trip out through the loopback interface and
back, purely to cross between two subpatches in the same Pd instance. Both
ends are gone; `MOD_RECEIVE_` now takes `[r m-val] -> [list trim]` directly
into the per-channel `dbtorms`/`clip` chains.

So the last object doing socket work inside the audio callback is gone, and
the routing it existed to perform is now a plain send/receive pair.

### The GUI is served read-only

`--read-only` was added to the Open Stage Control command line, so a browser
pointed at 9001 can drive the interface but cannot edit the layout or the
session history underneath a running app.

It was first written as `--readonly`, which is not an option — the real flag
is hyphenated, the server bundle reads the key `readOnly`, and the launcher
does not run yargs in strict mode. The app would have started normally, the
GUI would still have been editable, and nothing would have said so. Caught by
running the bundled server's own `--help` rather than trusting the spelling.
Worth the habit for any flag passed to a child process: there is no compiler
between a string literal and another program's parser.

### Verification

| Check | Result |
|---|---|
| Patch loads (Pd 0.56-2, headless, all search paths) | zero errors, zero creation failures |
| `#X connect` indices after the deletions | all resolve; 18 objects in the receive canvas, 27 in `MOD_RECEIVE_` |
| `9009` / `netreceive` / `netsend` anywhere in `_main.pd` | none |
| `--read-only` present in the bundled server's CLI | yes; `--readonly` is not |
| Build and runtime | built, installed and tested by the author — works |
| Merge to `main` | fast-forward; resulting tree byte-identical to the branch |

The index audit matters more than the clean load. Pd stores connections as
positional indices, and comments and number boxes occupy indices too, so
deleting an object silently renumbers everything after it. A patch can parse
happily while having quietly rewired itself.

### Left alone

- **`MESSAGE_SEND___`** is now an empty subpatch — the canvas and its
  `#X restore` remain with nothing inside. Loads fine; it is a stub that
  could be deleted.
- **`[r o-s-c-messages-DUMMY]`** feeds the multitouch debounce chain, and
  nothing sends to that symbol, so the chain is silent. Assumed deliberate.
- **`juce-port-dev`** (preset save/load via the O-S-C state API) is now
  ~70 commits behind `main`, and `alacarte-prototype` is remote-only. Neither
  is merged.
- **The `undefined` error** is still unchased. One log line in
  `OscBridge::forward` would name the offending address.

### Session cost and energy

**Scope note.** This covers **all three 9 September entries** -- the orphan fix,
the crash fix, and this one -- not just the closing turns. They share one
transcript, so they cannot be separated, and the two earlier entries carry no
cost section of their own.

| Metric | Value |
|---|---|
| **Cost** | **$27.79** (measured) |
| **Turns** | 212 assistant turns on `claude-opus-5` |
| **Active time** | ~122 minutes (sum of inter-turn gaps under 10 minutes) |
| **Energy -- inference** | ~0.1-0.4 kWh (**order-of-magnitude estimate**) |
| **Energy -- local compute** | not measured this time |

| | tokens | rate /MTok | cost |
|---|---:|---:|---:|
| input | 424 | $5.00 | $0.00 |
| cache write | 645,394 | $6.25 | $4.03 |
| cache read | 37,056,554 | $0.50 | $18.53 |
| output | 209,232 | $25.00 | $5.23 |
| | | **total** | **$27.79** |

Same method as the 6 September (later) entry: token counts come from this
session's own transcript, deduplicated by `message.id` before summing, and
records whose model is `<synthetic>` are excluded. Skipping the dedupe roughly
doubles the figure.

**Cache reads are 67% of the bill**, down from 79% on 6 September, and output
rose to 19% from 14%. That shift is the shape of the work rather than an
improvement in efficiency: this day had more writing and fewer long
investigation passes over a large context.

**Two caveats on comparing this with the 6 September figure.**

1. The same transcript's 6 September portion now measures **$36.55 over 249
   turns**, against the **$30.88 over 221 turns** recorded in that entry. The
   entry was written before the session ended, so its number is a snapshot
   taken mid-session, not an error. The larger figure is the complete one.
2. **Energy is not measured and should not be quoted as if it were.** No
   per-token energy figure is published for this model, and it is not
   observable client-side; the range above applies a generic
   frontier-inference figure to 212 requests dominated by 37M tokens of
   prefill. Local compute is omitted rather than guessed -- the builds that
   confirmed this work were run by the author, not from here, and the
   transcript records no command durations to total up.

*(Units: watts are power, kWh are energy. The kWh rows are what was consumed.)*

---

## 16–17 November 2026 — step locks, and an fx-send reset that never reached the GUI

Three pull requests to `main`: #56 (the fx-send fix), #57 (step locks), and the
documentation catch-up that carries this entry.

### Step locks (PR #57, merge `7026431`)

A synth's parameters can now hold a value per note-sequencer step. The full
write-up is [`docs/step-locks/README.md`](../step-locks/README.md). In short:

- The disconnected "sequencer record/playback" pair inside `f.seq.record` was
  rewritten to hold two 128-step tables per parameter, a value and a mute mask.
  `f.seq.automater` passes it every value the parameter receives and turns the
  note sequencer's `seqposition` into a step number.
- The GUI has three buttons per synth: **STEP WRITE**, **STEP MUTE** and **STEP
  CLEAR**. The step panel shows a filled flag (playing) or an outline (muted).
  The names began as LOCK / LOCK MUTE / LOCK CLEAR. "Lock" reads as "can't be
  moved" to anyone who doesn't know Elektron's parameter locks.
- `src/tools/steplock-probe.py` tests it headless in six cycles.

Found along the way:

- **A reset closed lock playback for good.** In the app, locks never played.
  The headless probe had missed it, because it never sent a reset before
  playback. Fixed in `bc38fef`.
- **LOCK CLEAR reset the whole synth's automation.** It sent on `seq-reset`, a
  name `f.seq.record` already used for the record/loop automation. It now has
  its own symbol, `seq-lock-clear`, and the probe checks both ways round.
- **STEP MUTE needed STEP WRITE on.** The tap handler checked mute inside the
  write branch. It is now independent, as asked, and checked with a finger hold
  on a tablet.

### The fx-send reset (PR #56, `0b76855`)

Every synth reset logged `oscparse: no method for 'fxsend1'` and the same from
`formuls_oscout`. The `FXSEND` subpatch in `f.util.oscinparse.pd` sent the bare
message `fxsend1 0` to `message-collect`. Every other sender there goes through
`[oscformat]` first. So the GUI's fx send was never told it had gone back to 0;
the audio was fine, because that reset goes through `to-faust`. Reproduced
headless on `main` and fixed by swapping the message box for
`[oscformat fxsend$1]`.

### Rebasing a Pd patch

Rebasing step locks onto `main` conflicted in `f.seq.automater.pd`. `b1184fa` had
moved loose boxes into a `LAZY_RECORD_ARMING` subpatch, which renumbered the
top-level objects: the route went from 61 to 60, and the new `send` from 79 to 62.
Pd connects objects by position, so the branch's edit was rebuilt on `main`'s
file with the new numbers and checked by object, not just by text. A patch edit
that merges cleanly can still point at the wrong object, so check what each new
connection lands on.

### Documentation catch-up

A check of the week's commits against `docs/` found these gaps, now filled:

- step locks: undocumented
- the SIGPIPE fix: in its commit message only
- `version-check` as `main`'s required check: not in `release.md`
- `AGENTS.md` still described the GUI server as a node child process on UDP 9000
- `docs/headroom/README.md` still opened "Nothing here has been implemented" and
  pointed at the deleted `POLYPHONY_PARSE` subpatch
- the `docs/README.md` branch map still called `juce-port` live and the effects
  order unmerged

`docs/README.md` now has a section 12 listing each November change and where it
is written up.

### Not done

- CPU cost of step locks with many locks set.
- Whether locks survive a saved state. Nothing saves them.
- Linux, Windows and the plugins: built for neither feature, and CI's platform
  builds don't run for PRs that touch only `src/pd` or `src/gui`.

## 17–18 November 2026 — the 0.3.4 release

[formuls 0.3.4](https://github.com/jrdooley/formuls/releases/tag/v0.3.4) was
published on 18 November 2026. It carries step locks (PR #57), the fx-send reset
fix (PR #56) and the PR #59 changes: filter pitch track with ADSR on, and the
taller sequencer modal.

- **Version bump.** PR #60 (merge `3fb2822`) changed 12 files, not the 11 in
  the usual list: `src/tools/sign-macos-plugin.sh` has the version in its usage
  comment too. Tag `v0.3.4` passed CI on all platforms, and CI drafted the
  release with six archives.
- **Notarisation.** `notarytool` refused with HTTP 403 "A required agreement is
  missing or has expired" until Apple's updated developer agreement was
  accepted. Even then, the error took about a day to clear, with nothing
  changed on the Mac. `xcrun notarytool history --keychain-profile <profile>`
  is a read-only check of whether the account is unblocked.
- **Signing without a rebuild.** The app and plugins were already built and
  signed, so `src/tools/sign-macos.sh` and `src/tools/sign-macos-plugin.sh`
  notarised them in place, then stapled and zipped them again. Each bundle was
  checked inside the final zip (`stapler validate`, `codesign --verify --deep
  --strict`, `Authority=Developer ID Application`). Each zip was downloaded back
  from the release and its hash matched the local file. The zips replaced CI's
  `-unsigned` Mac zips.
- **Appliance image.** formuls-embedded PR #5 (merge `45e691a`) pins
  `upstream/formuls` at `3fb2822`. Image `formuls-20261117-x86_64.img` (sha256
  `8ba58c6a…6c9d`) boots in QEMU, the formuls service runs, and it reports
  commit `3fb2822`. It isn't attached to the GitHub release.

### Not done

- Opening the notarised app, or loading the plugins, on a Mac that didn't build
  them. The build Mac has Gatekeeper turned off.
- The image on real appliance hardware.

## 21 November 2026 — fixes for 0.3.5

Branch `fixes-0.3.5`, from `cd4db22`.

- **Quantise after the automation.** The bpm-synced quantisers (delay time, AM
  frequency, attack, decay, release) acted on the GUI value *before*
  `f.seq.automater`, so a recorded gesture was stored already snapped and
  switching quantise afterwards changed nothing. `f.util.oscformat` gained an
  eighth argument: `1` routes the automater's output out on
  `$1-$3-hook-out` and takes the Faust-bound value back on `$1-$3-hook-in`,
  and the quantisers now sit there. The automater itself quantises to the
  list's levels, so the GUI echo snaps to equidistant positions (6 for AM, 5
  for delay, 7 for A/D/R). The automater's own quantiser now uses steps+1
  equal bins; before, its top level was reachable only at exactly 1 (FM
  frequency: now 11 levels).
  - Measured headless, `f.util.oscinparse` with a recorded ramp, then quantise
    switched on: `main` sent 100 raw values to Faust; the change sends only the
    quantised set. Live quantise (nothing recorded) gives the same Faust values
    as `main` for all six parameters.
  - Found on the way: **decay quantise never reached Faust** on `main` (the
    quantised path's `[spigot]` was unconnected). Delay and AM resent a stale
    quantised value on any bpm change while quantise was off; now gated.
- **STEP CLEAR is a held mode.** Held, a tap on a marked step forgets that
  step on every parameter (`/steplockclearN <step>` → `seq-step-clear` →
  `seqstepclear` in `f.seq.record`). RESET still forgets every step.
  `steplock-probe.py` gained the case; it fails on `main` and passes here.
- **GUI**: AUDIO RECORD at the left of the reset row, POWER OFF at its right;
  TEST TONE button removed (its address was `/testone`, a typo, so it never
  played); KEYS hidden (MIDI IN, which lives inside it, is hidden with it);
  sequencer-modal menus anchored left and aligned vertically to stay inside
  the modal (three had the key misspelt `alighH`); STEP WRITE/MUTE/CLEAR in a
  half-height row above FREQ SNAP / play / ASYNC; X and Y hold added to the
  modal's mode column. `docs/gui/osc-contract.csv` regenerated.
- Version 0.3.5 (12 files).
- **Follow-up after James tried it.** (1) The step row was too small: STEP
  WRITE/MUTE/CLEAR and FREQ SNAP/play/ASYNC are now equal rows, 7.5% of the
  modal each. (2) Attack/decay/release quantise now gives beat multiples at
  the master tempo (0.125, 0.25, 0.5, 0.75, 1, 2, 4 beats, left to right).
  Before, it fed `multiple x 120/bpm` straight in as Faust's 0..1 value, which
  Faust reads as `20 x (0.9999 x + 0.0001)` seconds after a `pow 3.5/3.1`
  SCALE, so most positions were nowhere near the beat and 1, 2 and 4 all
  clipped to 20 s. Now `60/bpm` seconds per beat and an `[expr]` inverting
  both. Measured headless: the seconds reaching Faust, divided by the beat,
  are exactly the seven multiples at 120 and at 90 bpm, and a tempo change
  re-times a held value.

## 18 December 2026 — pitchshift replaced

Reported: shifting by n semitones didn't clearly sound like n semitones, and
sidebands gave a ring-modulation effect.

- **Cause, measured:** `ef.transpose(1024,512)` crossfades two read heads 1024
  samples apart, which are out of phase for almost any input frequency. A
  220 Hz sine shifted +12 came out at 407.5 and 454.5 Hz with nothing at 440.
  Partials sit on a |1−r|·SR/1024 grid (47 Hz at +12): 15–92 cents error and
  8–17 % tremolo.
- **Fix:** a pitch-synchronous 4-head Hann granular shifter in `ffx.lib`. The
  grain is a whole number of periods of `oscfreq`, read by re-declaring
  fsynth.lib's identical slider (Faust merges them into one widget), so there
  is no Pd or OSC change. Each head latches its grain length at zero gain, so
  note changes don't click. Single notes: SAR +24..+42 dB (was −14..+3),
  ≤ 0.1 cent, no tremolo, attacks unchanged.
- **Evaluated and not adopted:** longer `ef.transpose` windows, plain granular
  shifters, `ef.doppler_shift`, Juillerat et al.'s "Rollers" subband shifter,
  and a subband phase-multiplication variant. The variant is best on chords
  and inharmonic FM, but costs 15–35× the CPU and softens attacks.
- **Open:** CPU on the N97 is unmeasured (6.2 → 17.5 ns/sample per instance on
  a Mac). Chords, odd FM ratios and `oscsliderange` glides are not period-locked.
- Write-up and harness: [`docs/pitchshift/`](../pitchshift/README.md).

## 19–28 December 2026 — modulation, synth workers, and the 0.3.6 release

Everything merged after 0.3.5: PRs #66 to #83, then the version bump. The
pitch shifter has its own section above.

- **Modulation (#73 to #76).** BPM takes chaos, LFO and external mod. The
  freezer's level, repeater send and feedback follow theirs; the level slider
  never had, because the GUI and Pd used different names. LFO rate and depth on
  the freezer were curved twice, so **LFOs set by ear there now run
  differently**. Modulation works before a control is first moved: the
  automater's record-pause gate started shut, and only a GUI value opened it.
- **Resets (#72, #75).** FX ROUTING bypasses were reset on screen but not in the
  sound: `fxorder` went to a name nothing receives.
- **Sound (#69 to #71).** Saturation drive 2 with make-up gain. The limiter and
  widener in `ffx.lib` changed too, but `formuls.dsp` uses neither.
- **Synth workers (#77, #80 to #82).** The six synths run on two worker threads,
  64 samples later and otherwise identical. Mechanism, measurements and traps:
  [`efficiency/README.md`](../efficiency/README.md), "Synth workers in the apps
  and plugins".
- **Smoother callbacks (#77).** The 427 automaters no longer share two clocks,
  and the freezer's FFTs run only while it is in use.
- **INSTALL button (#66)**, on the appliance's live USB stick only.
- **How the repositories fit together.** Shared work starts in this repository's
  `main` and only travels down, to the branches and images built on it. Fix a
  shared bug here, not further down. formuls-embedded's `scripts/cascade.sh`
  opens the pull requests and `docs/structure.md` there explains it.
- **README** covers Windows, Linux and the plugins; it still said Apple Silicon
  only.

### Start-up pause on the appliance: cause found, fix not in 0.3.6

Started from a USB 2 stick, the first audio callback on the G5 took 3.3 s, and
6.4 s on the next boot. Linux reads a program from disk as each part is first
used. A worker then waits for the disk inside a callback, and the audio thread
**spins** in `Pool::finish()` until the worker is done.

In an emulator with one disk read per second, the longest pause was 18 to 21 s,
and a worker had waited for the disk in every run. A helper thread that loads
the program files first, with a wait of about 5 s at the most, brought it to 4.2
to 4.7 s. At ten reads per second it did not help (1.7 to 1.9 s without, 2.2 to
2.8 s with), and starts on the slowed disks took 5 to 17 s longer, which the
loading only partly explains. James decided to leave it out and keep the work.

Two wrong turns:

- The cause was first named, then ruled out by a test that limited the disk's
  *speed*. What matters is how long each read takes. The kernel's "RT throttling
  activated" at each pause brought it back.
- `mlockall` fixed the pause but cannot be interrupted: on the slowest disk it
  held the start up for 4 min 46 s.

On the same stick formuls once did not start at all. That was formuls-embedded:
its display unit gave up after 30 s, and systemd does not retry a unit whose
requirement failed. Fixed there (PR #22).

### The release

[formuls 0.3.6](https://github.com/jrdooley/formuls/releases/tag/v0.3.6) was
published on 29 December 2026.

- **Version bump.** PR #85 (merge `3497322`), which is also the tag `v0.3.6`. CI
  passed on all platforms and drafted the release with six archives.
- **Signed Mac builds.** The app and plugins were built, signed and notarised
  locally from the same files, and replaced CI's `-unsigned` zips. After
  publishing, all six archives were downloaded without signing in and matched
  their checksums. James tested the Mac app and plugins by hand first.
- **Notarising needs the Mac unlocked.** With the screen locked, `notarytool`
  says "No Keychain password item found for profile", as if the login had never
  been stored. `codesign` still works, so the build only fails at the upload.
- **Mac jobs that never start.** Twice, GitHub had no Mac runner and cancelled
  the job after 15 minutes with no steps run. Rerunning that one job was enough.
- **First cascade.** 0.3.6 was the first release to travel down with
  `scripts/cascade.sh`. Every version bump will conflict there, because the
  version number sits next to lines that only the lower branches have. Merge
  those by hand, then check that the branch's own changes are the same as before.
- **Appliance image.** formuls-embedded PR #23 pins `upstream/formuls` at
  `3497322`. Image `formuls-20261228-x86_64.img` (sha256 `0d946d4e…4e5431`)
  passed its checks in QEMU: right commit, no failed units, page served, clean
  stop. It isn't attached to the GitHub release. James ran it on the G5 on
  29 December 2026 and it passed.

### Not done

- The Linux and Windows plugins in a real DAW.
- The Windows app on a real PC with a sound card.
- The Mac builds on a Mac that didn't build them. The build Mac has Gatekeeper
  turned off, so it can't show a warning.
