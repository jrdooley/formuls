# Build and diagnostic tools

## brand-osc.sh

Replaces the Open Stage Control client's greeting header

```
Open Stage Control <span class="version">v1.31.0</span>
```

with formuls' own name and version

```
formuls <span class="version">0.3.0-beta</span>
```

Both build scripts call it straight after unpacking the downloaded Open
Stage Control package, so the shipped GUI never carries the toolkit's
branding:

```bash
./brand-osc.sh <open-stage-control-dir> <version>
```

It also sets the browser tab's title to `formuls v0.3.0-beta`, in the three
places that set it: a `<title>` in `index.html` for while the page loads, the
default title in `index.js`, and the `setTitle` event in `callbacks.js`, which
would append the session's file name.

It matches on the header text rather than on a line number (the header is
at line 40 in 1.31.0, but that moves whenever Open Stage Control is
updated), and **fails the build** if the markup no longer matches, rather
than silently shipping unbranded. Re-running it on an already-branded tree
is a no-op, so rebuilds are safe. Written in POSIX sh without `sed -i`, so
it behaves identically on macOS and Linux.

To rebrand an already-built app in place, point it at the bundle and
re-sign:

```bash
./brand-osc.sh /path/to/formuls.app/Contents/Resources/gui/open-stage-control 0.3.0-beta
codesign --force --deep -s - /path/to/formuls.app
```

Only needed for an app that was built before branding was wired into the
build scripts; a fresh build is branded already.


## patch-osc-perf.py

Performance surgery on the same downloaded Open Stage Control package. Both
build scripts run it straight after unpacking:

```bash
python3 src/tools/patch-osc-perf.py build/gui/open-stage-control
```

**Applied always.** `IpcServer.send` ships serialising its payload once per
connected client:

```js
for (var s in i) ... i[s].send(e, t)      // JSON.stringify per client
```

so one parameter move costs N `JSON.stringify` calls for N tablets. The patch
serialises once and hands every client the same string. Worth −4.5% of server
CPU with four clients connected, nothing with one, and no behavioural change.

**Opt-in: `--batch-ms N`.** Also coalesces broadcast value updates into one
WebSocket frame per N ms, using the `bundle` event the client has always
handled but that no server release sends. At four clients that is −64% server
CPU and 83× fewer frames — but it makes the *client* do 32% more work, in
12 ms slabs instead of 0.1 ms slivers. Since a saturated tablet main thread is
what drops the connection in the first place, it is off by default. Turn it on
when the server or the access point is the bottleneck rather than the tablet.

Measurements, and the rig that produced them, are in `docs/gui/`.

Same contract as `brand-osc.sh`: matched on the code rather than line numbers
or byte offsets (it is a webpack bundle, so both move on every upgrade), a
hard failure if an anchor is missing, and a no-op on an already-patched tree.
Python rather than sh because the anchors are long minified strings full of
characters `sed` would need escaping for, and BSD and GNU `sed` disagree about
several of them.


## flatten-session.py

Writes the session the app actually ships. `src/gui/_main.json` is authored
with clones, whose contents take their ids and values from
`@{parent.variables...}`. Every widget carrying a reference like that
registers a global listener, and every other widget's creation calls it, so
Open Stage Control's load time grows with the square of the widget count. This
resolves those references once, at build time:

```bash
python3 flatten-session.py src/gui/_main.json build/gui/_main.json \
    --defaults osc-defaults-1.31.0.json --osc-package build/gui/open-stage-control \
    --template-tab formuls0 --template-tab Widgets
```

- every clone is replaced by the widget it renders, and the clone's geometry,
  `css`, `interaction:false` and `visible:false` are carried onto it;
- static references (`@{parent.variables...}`, `@{this.variables...}`,
  `@{parent.id}`, `@{this.id}`) are resolved. Everything dynamic is left as
  written: `OSC{}`, `JS{}`, `#{}`, `@{otherWidget.value}`, `@{this.value}` and
  scripts;
- the template tabs become empty hidden tabs **in the same position**, because
  Pd reads the selected synth from the root tab index;
- props equal to the type's default are dropped, as are props the type does not
  define. o-s-c's parser refills the first and deletes the second.

Both build scripts run it after `patch-osc-perf.py`. Measured on an M5, load
drops from 10.9 s to 3.6 s, and each incoming message costs 28% less. The
flattened file is 2.5 MB against 1.7 MB.

**Edit `src/gui/_main.json`, never the flattened output.** A dev build that
finds `src/gui` by walking up the tree (`ResourceLocator.h`) loads the
unflattened source: identical behaviour, just the old load time.

It is a line-by-line port of o-s-c 1.31's `Widget.resolveProp`,
`balancedReplace` and `balanced-match`. The quirks are reproduced, not fixed:

- nested `@{}` values are spliced in with `String()`, so objects become
  `[object Object]`;
- inside `OSC{}`, arguments are split on commas *before* values are
  substituted, so a value that would change that split is left as a reference;
- a clone override that does not parse never applies.

It prints a note when it meets one of these, and **fails the build** on anything
it does not model, in the style of `patch-osc-perf.py`:
- scoped clones or `fragment` widgets;
- an ambiguous clone target;
- a clone prop that would be lost;
- `css` set on both a clone and its content in a way that compounds;
- a reference to a widget that only exists in a template tab;
- an o-s-c package whose version differs from the defaults table.

**`osc-defaults-1.31.0.json`** is each widget type's defaults, read from the
1.31.0 client's widget classes. Only the browser bundle holds them, so they
are extracted rather than computed. When the vendored o-s-c version changes,
the build stops until it is regenerated: load any session in the new client
and run `docs/gui/tools/session/extract-defaults.js` in its console.

**Verifying a change to it.** The reference is o-s-c itself:
`docs/gui/tools/session/` fingerprints every widget of the original and
flattened sessions in a browser (resolved props, values, geometry, computed
style, popups) and compares them. The only differences should be the clone
props moved deliberately. See `docs/gui/session-size.md`.

## compile-compounds.py

Runs after `flatten-session.py`. Turns each `slider` compound (15 stacked widgets)
into one canvas, drawn and touched by `src/gui/compounds/slider-lib.js`, and each
128-step `seqsteppanel` (385 widgets) into one, by `sequencer-lib.js`. Pd keeps its
per-parameter addresses: `src/gui/formuls-module.js`, an o-s-c server module, does
the translation from the `compounds.json` this writes.

It also:
- migrates the state file to the packed values;
- rewrites the outside references to a sub-widget (`@{saturation1.value}` ->
  `@{saturation1_c.value.0}`);
- hooks the mode inputs to redraw the canvases they gate;
- wires a widget left on the same address as a canvas slot (the master-panel reverb
  faders) to that slot, both ways, so the pair stays in step on one tablet.

A compound whose wiring is not static is left as authored.

The app passes `--custom-module` only when both the module and `compounds.json` sit
next to the session, so a dev run from `src/gui` is unaffected.

Verifying a change: `docs/gui/tools/session/` has the harness. It records the OSC a
one-compound session sends for a fixed set of gestures, sends both versions the same
Pd-side messages, and compares the state-recall bursts. See
`docs/gui/session-size.md`, "B, implemented".

## check-gestures.mjs

Checks that the canvas compounds send exactly what o-s-c's own widgets send. Run it
after changing `src/gui/compounds/*.js`, `compile-compounds.py`, `formuls-module.js`,
or the vendored o-s-c version:

    formuls-0.3.1.app/Contents/Resources/gui/node src/tools/check-gestures.mjs

It needs node 22+ (the vendored node is fine) and Chrome; there are no npm packages.

It builds a one-compound slider session and a one-panel sequencer session from
`src/gui/_main.json`, each two ways: native widgets, and compiled to a canvas. Each is
served with the vendored o-s-c (the canvas with the module), and the script drives
the same real mouse gestures in headless Chrome over the DevTools protocol. A UDP
socket stands in for Pd, and the script compares what each variant sent, gesture by
gesture. Mode switches are sent to the server over UDP, as Pd sends them.

There are 20 gestures:
- slider: taps, snap-drag, double tap, drag past the end, one drag per mode layer,
  mod cells, parameter select;
- sequencer: taps, row and column drags, drags across steps in mixed states, and
  quantised fader taps and drags.

Exit status 0 means identical. 1 means a difference, printed side by side. 2 means
the harness failed.

Options:
- `--osc-dir` defaults to `build/gui`, then the newest app bundle.
- `--chrome`
- `--port` takes four ports from 9061; never 9000/9001.
- `--keep` keeps the generated sessions.
- `--verbose` prints every message.

Not covered: exact ties between quantise steps. No pixel position lands exactly
halfway between two steps.

## check-reset-coverage.py

Checks that every parameter carrying chaos/LFO/mod sub-widgets in
`gui/_main.json` is reset by `f.util.reset.pd`, with the right abstraction
for its widget type and the right mod-matrix flag:

```bash
python3 src/tools/check-reset-coverage.py
```

The same parameter is declared in two places -- the interface builds the
widgets, and Pd zeroes them on reset -- and Pd has no way to derive the
second from the first. When the two drift, nothing complains: Pd sends to an
address no widget owns and the interface never hears about the widget it was
never told to move. That is how the Sequencer Add/Drop, Chorus/Phaser,
Saturation/Bitcrush, Pitchshift, Gate Threshold/Release and Flam widgets came
to sit through a reset untouched, along with Filter Type, Sequencer
Swing/Delay/Warp and Pitch Repeat.

Run it after adding a parameter or renaming a widget. It exits non-zero and
names the fix for each mismatch.


## osc-contract.py

Writes down the OSC addresses the control interface exposes, as
`docs/gui/osc-contract.csv`, and checks the file is still current:

```bash
python3 src/tools/osc-contract.py           # regenerate
python3 src/tools/osc-contract.py --check   # exits non-zero if out of date
```

Addresses are **widget ids**: 943 of the 964 authored widgets have
`address: "auto"`, which Open Stage Control resolves to `/` + the widget's
id. Nothing declares that agreement anywhere, so renaming a widget renames a
parameter, and a message sent to an address no widget owns fails silently at
both ends -- the same drift `check-reset-coverage.py` exists for, in the
other direction.

One row per address: how many widgets sit on it, whether anything can send it
(`both`) or only Pd writes to it (`pd->gui`), its parameter stem and
modulation layer, its range, quantisation and rounding, and its default from
the state file. It imports `flatten-session.py` and runs the real flattener
with the build scripts' template tabs, because most widgets are named
`attack@{parent.variables.n}` inside a clone and those ids do not exist until
o-s-c resolves them.

As for `flatten-session.py` and `compile-compounds.py`, anything it cannot
model is a hard failure rather than a silent row: an unknown widget type, an
id still carrying `@{...}` after flattening, or an id that cannot be an OSC
address segment at all. The last one is not hypothetical -- in the session as
it stood at `a5396e7`, the `velocity` family's cloned widgets came out named
`velocityact{"n":1,"colour":"#e53db8"}`, the clone's whole variables object
spliced into the id by the resolution quirk `flatten-session.py` documents.
That is 90 addresses no message could ever reach. The 0.3.2 session resolves
them properly; run the checker against an older one and it stops.

`--check` names every address added, removed or changed, so a widget rename
that silently moves a parameter's address stops a build instead of a
performance. `.github/workflows/checks.yml` runs it on every push and pull
request, with `check-reset-coverage.py`.


## bpm-probe

Loads the real `pd/_main.pd` under libpd, drives BPM over genuine OSC to
udp 9000 exactly as the Open Stage Control GUI does, and measures the beat
rate `abl_link~` actually produces after each change. It needs no audio
device and no tablet, so BPM behaviour can be tested in isolation from the
GUI.

Build (libpd must already be built -- see `src/app/README.md`):

```bash
LP=../libs/libpd
clang++ -std=c++17 -O2 -w -I$LP/cpp -I$LP/libpd_wrapper \
    -I$LP/libpd_wrapper/util -I$LP/pure-data/src \
    bpm-probe.cpp $LP/libs/libpd.dylib -Wl,-rpath,$LP/libs -o bpm-probe
```

Run it against an assembled app's patch folder (it needs the faust and
`abl_link~` externals, which only exist in a built app):

```bash
./bpm-probe /path/to/formuls.app/Contents/Resources/pd
```

It renders in real time deliberately: `abl_link~` derives its beat from the
host clock, so running flat out makes the beat appear frozen and produces
completely misleading results.

### IMPORTANT: the app runs a *copy* of the patch

`build-macOS.sh` copies `src/pd` into `formuls.app/Contents/Resources/pd`.
Editing `src/pd/_main.pd` therefore has **no effect on an already-built
app** until you re-run the build script (or copy the patch in by hand).
Check with:

```bash
diff src/pd/_main.pd /path/to/formuls.app/Contents/Resources/pd/_main.pd
```

Run bpm-probe against the source patch (plus a built app's externals, which
are not in the repo) to test patch edits without rebuilding:

```bash
mkdir -p /tmp/pd-test && cp -R src/pd/* /tmp/pd-test/
cp -R /path/to/formuls.app/Contents/Resources/pd/externals /tmp/pd-test/externals
./bpm-probe /tmp/pd-test
```

### What it has established so far

- `abl_link~` on its own accepts repeated tempo changes correctly, and
  ignores a bogus `tempo 0` without needing a restart.
- The full `_main.pd`, driven by OSC on `/bpm`, also follows repeated
  changes correctly (90, 160, 100, 160 all measured exact).
- So neither the external's tempo path nor the patch's core BPM chain is
  inherently broken, and compiling the external into libpd would not change
  any of this -- static linking only affects how an object is *found*, not
  how it behaves once created.
- `bpmhold` does not block changes: it stores the current BPM, and
  *releasing* it restores that stored value, silently discarding anything
  set while it was engaged.

The first measurement after a change often reads negative -- the patch
sends `reset` to `abl_link~`, so the beat counter jumps backwards once.
That is an artefact of the probe, not a fault.


## automation-probe.py

Records a gesture into one `f.seq.automater` and reports every discontinuity
in the value it sends towards Faust:

```bash
python3 src/tools/automation-probe.py
python3 src/tools/automation-probe.py --gesture triangle --press 520
```

It builds a throwaway patch that drives a single automater the way the running
app does -- both master throttles, a beat on `clockin`, `record 1`, a gesture,
`record 0` -- runs it under `pd -nogui`, and diffs consecutive output frames.
It needs no audio device, no GUI, no externals and no built app: the automater
and everything under it are plain Pd, so a run costs about as long as the
timeline it simulates (four seconds by default).

A step in that value is what a click sounds like, so this is the cheapest way
to tell a real automation fault from a Faust smoothing problem. It answers a
question reading the patch cannot: *when* a value moves, relative to the beat
and to the record button.

`--gesture` picks what the take records. `ramp` sweeps 0 to 1. `triangle`
returns to where it started, so a correct implementation loops it with no step
at all -- the useful one for judging a fix. `hold` never moves, so any step it
reports is the harness's own fault and not the patch's; run it first when a
result looks surprising.

`--press` and `--release` move the take relative to the beat grid, which is the
axis most automation faults vary along. `--trace` prints every frame.

### Comparing revisions

`--rev` extracts one revision's `controlabstractions` and probes that instead of
the working tree, which is how to tell a regression from something that was
always broken:

```bash
python3 src/tools/automation-probe.py --gesture triangle              # working tree
python3 src/tools/automation-probe.py --gesture triangle --rev HEAD   # last commit
python3 src/tools/automation-probe.py --gesture triangle --rev 2194d48
```

Errors Pd reports while loading a historical tree are printed with the object
that caused them, so an old revision's broken objects are visible rather than
silently changing the result.

### What it has established so far

- **Was open:** releasing the record button steps the parameter by an arbitrary
  amount. Automation playback is armed as soon as recording starts, so the
  first beat *during* the take sets the read head running underneath it;
  releasing record swaps the output onto that head mid-gesture. Measured steps
  of +0.72, -0.19, -0.48 and -0.25 for the same gesture, varying only with when
  record was pressed relative to the beat. Reproduce with:

  ```bash
  python3 src/tools/automation-probe.py --gesture triangle --press 520
  ```

- The fault is **not** a regression. `--rev 2194d48`, the commit that
  introduced the JUCE front end and predates all the efficiency work,
  reproduces it exactly.
- **Fixed** (`cd94ae0`, then `e0c6797`): a gate on `clockin`, held closed while
  *this* parameter is taking a gesture (`$0-record-on-off`), in
  `f.seq.automater`'s `TIMING_+_SCHEDULING______`. The parameter holds its last
  live value until the next beat, then playback starts from index 0.
- **The remaining step is by design, and is smoothed in Faust.** That restart,
  and every loop wrap, still jump from where the gesture ended to where it began.
  The jump was audible only on synth parameters Faust did not smooth: the
  oscillator frequency in mono mode (ADSR off), `fmfreq`, `fmdepth` and `noise`.
  Those now pass through `si.smoo` in `src/faust/fsynth.lib`. A 5 ms glide on
  playback in this patch was tried first and also removed the click, but the
  diagnosis showed the cause was in the synth, so the fix went there. See
  `docs/audio-dropouts/README.md`.
- Nothing in the Pd value path smooths. The `[line 0 5]` in
  `VALUE_READ_EVOLUTION_SEND` only ever receives bare floats, so it passes them
  straight through; whether a step is audible depends entirely on whether the
  Faust parameter carries `si.smoo`.

## steplock-probe.py

Writes step locks into one `f.seq.automater` headless in Pd, the way a synth's
GUI would (per-synth `seq-*` messages plus bare value floats), then walks an
8-step sequence six times and compares the value each step leaves the parameter
at with what the locks say: written, muted, unmuted, playback off, after an
automation reset (locks must survive) and after a lock clear (they must be gone).
Exits non-zero on any mismatch.

```bash
python3 src/tools/steplock-probe.py
python3 src/tools/steplock-probe.py --trace     # every value and beat, timed
```

It borrows `automation-probe.py`'s patch writer and Pd runner, so the same `--pd`
and `--path` apply. The feature is described in
[`../../docs/step-locks/README.md`](../../docs/step-locks/README.md).

## quantise-probe.py

Checks what the pitch quantiser (`f.util.keyselector`) snaps each note to,
against the nearest pitch of the PITCH GAMUT. It builds a throwaway patch
that copies `NOTE_SNAP` in `f.util.oscinparse` with the quantiser on. Each
MIDI note *n* goes in as the GUI value *n*/132 and is scaled to a gamut
index (`* (gamut length * 11)`). That index goes into the real
abstraction, with `master-pitch-gamut`, `pitch-gamut-length` and
`scale-root-note` set as `pitch-gamut-parse` and `f.util.masterkey` set
them. With the quantiser off, the same value plays *n*, so *n* is the pitch
the quantiser is given.

```bash
python3 src/tools/quantise-probe.py                        # built-in gamuts, exact and nudged
python3 src/tools/quantise-probe.py --gamut "0 2 4 7 9" --root 2 --show
python3 src/tools/quantise-probe.py --all-notes            # all 132 notes, not just C4..B4
python3 src/tools/quantise-probe.py --rev <commit>         # an older quantiser
```

- **Failure:** a note that is in the gamut comes out as a different pitch.
  The tool exits 1.
- **Also reported:** other notes that don't come out as their nearest gamut
  pitch. On an exact tie, either neighbour counts as nearest.
- **The root:** the gamut is relative to it. Root F with C, E and F active
  means F, A and B♭, so the expected result is root + the gamut pitch
  nearest to (*n* − root). A pitch that is in the gamut under both the old
  and the new root must not move when the root changes.
- **Built-in cases:** major (with root C and root D); C E F with root C and
  with root F (the root-change case); pentatonic; whole tone; a single
  note; a microtonal gamut; chromatic.
- **Nudge:** each case also runs with the GUI value 1e-7 low (`--nudge`
  sets a different amount). That is float32 rounding on its way over OSC,
  and it catches truncation where rounding is needed.
- **Microtonal gamuts:** only the integer pitches are checked for "in the
  gamut"; every pitch is checked for "nearest".

The original quantiser failed it in three ways:
- it picked gamut notes by **rank**, as if the gamut were evenly spaced
  (major: F → E; pentatonic: D → C and G → E);
- it added the root **after** snapping, so changing the root transposed
  everything (C E F with root F: F → A);
- it **truncated** (nudged by float rounding, an exact C gave B3).

The reworked `f.util.keyselector` passes, on all 132 notes. It snaps the
pitch to the nearest gamut pitch relative to the root, then applies
NOTE_GEN's offset in gamut steps. The probe recognises the original
one-inlet keyselector and models the `NOTE_SNAP` of its own time, so
`--rev` before/after comparisons stay fair:

```bash
python3 src/tools/quantise-probe.py --rev dd3c2a6          # the original: fails
```

Plain Pd only, with no
externals, audio or app; one case takes about a second.

## automater-load-bench.py

Measures what N `f.seq.automater` instances cost while they modulate (automation
playback, LFO, chaos, in any combination), plus the number of values each one
sends towards Faust per second. It runs Pd in `-batch` mode, so the figures are
deterministic, and needs no audio device or built app:

```bash
python3 src/tools/automater-load-bench.py -n 400 --modes playback lfo chaos
python3 src/tools/automater-load-bench.py -n 400 --modes chaos --rev HEAD~1
```

See `docs/efficiency/automater-modulation.md` for the results it produced.

## plugin-probe

A minimal plugin host for the plugin builds: it loads a bundle the way a DAW
does, renders a few seconds at 48 kHz, and connects to the plugin's GUI
WebSocket as a tablet would to send `/testtone` (the patch's 0.1 test tone).
VST3 everywhere, plus AU on macOS and LV2 on Linux.

```bash
cmake -S src/tools/plugin-probe -B build/plugin-probe -DCMAKE_BUILD_TYPE=Release
cmake --build build/plugin-probe --config Release
PROBE_MIN_PEAK=0.05 build/plugin-probe/plugin_probe_artefacts/Release/plugin_probe <bundle> 4 9001
```

Arguments: the bundle, the seconds to render, and the GUI port (9001 for
the first formuls in a process). A healthy build prints
`rendered 375 blocks, peak 0.0998...`. Environment options:

- `PROBE_MIN_PEAK=x`: exit 3 if the output never reaches `x` (CI uses 0.05).
- `PROBE_NO_EDITOR=1`: skip opening the editor (machines with no display).
- `PROBE_SHOW_EDITOR=1`: show the editor in a desktop window for `PROBE_SHOW_SECS`
  (default 2) and check it is on screen (on Windows and Linux, that the plugin created
  its own child window); `PROBE_SNAPSHOT=<png>` saves a capture of the window (Windows and Linux);
  on Linux, a plugin window the plugin mapped counts even when the host leaves its holder
  window unmapped (seen with JUCE's LV2 host in an emulated x86 VM, not on CI), and no
  snapshot is taken then. On a display with
  no window manager (Xvfb) the probe first creates the window manager atoms JUCE 9 assumes
  exist, or creating any window fails with BadAtom;
  `PROBE_REQUIRE_EDITOR=1` exits 4 if there is no editor or it does not show.
- `PROBE_BLOCK=n`: the block size (default 512).
- `PROBE_WATCH="/addr,..."` (or `*`): print each message the plugin sends the tablet to
  those addresses, with its time. `PROBE_EXPECT_GUI="/addr:from:to,..."`: exit 5 unless one
  arrives between those times; `PROBE_FORBID_GUI`, same form: exit 5 if one does. CI's
  MIDI check: with MIDI IN off a note-on must not update `/oscpitchgui1`; after
  `/midikeyboard1 1` one must (the default patch is silent, so it checks the patch, not audio).
- `PROBE_READY_ON="/addr"`: the times in `PROBE_GUI_AT`, `PROBE_NOTES_AT` and the
  expect/forbid windows count from the first message the plugin sends to that address
  (CI uses `/amphasereset1`, sent by the patch's start-up reset), and the run ends once
  the last of them has passed (`PROBE_LINGER=s` keeps going that much longer, to show late
  messages); exit 5 if it never arrives.
- `PROBE_NOTES_AT="secs:note,..."`: MIDI note-ons; `PROBE_GUI_AT="secs:address:value,..."`:
  tablet messages instead of the test tone; `PROBE_SEGMENTS="a,b,..."`: peaks between times.
- `PROBE_AWAY="a:b"`: the tablet drops its link at `a` and reconnects (same client id) at
  `b`, counted like `PROBE_GUI_AT`, to see what the server resyncs it with. Nothing is
  sent while it is away, so `PROBE_GUI_AT` times inside the gap wait until it is back.
- `PROBE_IDLE_FIRST=1`, `PROBE_CYCLES=n`, `PROBE_PATH2`, `PROBE_SAVE`, `PROBE_LOAD`,
  `PROBE_REALTIME=1`: host behaviours (an idle extra instance, reloading,
  saving and restoring state, real-time pacing).

The release workflow runs it on the Linux and Windows plugin builds.


## ws-stall-test

Checks that `WebSocketServer` (the plugin's and app's tablet server) never
blocks the thread that sends to a tablet, however badly the tablet keeps up.
It connects two raw WebSocket clients. One stops reading after the handshake
(a tablet on bad Wi-Fi, or a frozen browser tab); the other reads everything.
It then sends patch-reset-sized bursts of `receiveOsc` frames (9,000 each,
50 ms apart) from the main thread, which stands in for the host's message
thread.

```bash
cmake -S src/tools/ws-stall-test -B /tmp/wsst -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/wsst
/tmp/wsst/ws_stall_test_artefacts/Release/ws_stall_test                    # 40 resets: overflow
WS_STALL_RESETS=1 /tmp/wsst/ws_stall_test_artefacts/Release/ws_stall_test  # 1 reset: stall timeout
```

It exits 0 only if all of these hold:

- no `sendText` took longer than 50 ms;
- one reset still fits in the stalled client's queue;
- the good client received every message, in order;
- the stalled client was eventually disconnected, by overflow (40 resets,
  ~2 s) or by the 10 s stall timeout (1 reset).

Before the per-connection queue, the stalled client was dropped about 7,000
messages into the first reset; see `docs/embedded-gui/README.md`. It needs
to bind a local port, so it does not run inside a sandbox that forbids that.



## synth-workers-probe

Checks the synth workers (`src/faust/synth-workers.h`) in a built app's patch.
It plays the same six-synth passage with and without them and compares the
two: they must be identical, one tick (64 samples) apart. If they line up
without the shift, the workers never ran, and that is a failure too. It also
closes the patch and opens it again, to check that the workers end and come
back with it. `call:2` in place of `2` starts them as the plugins do. CI runs
both on Windows. It loads libpd at run time, so there is nothing to link:

```bash
clang++ -std=c++17 -O2 synth-workers-probe.cpp -o /tmp/probe
APP=/path/to/formuls.app/Contents
/tmp/probe render $APP/Frameworks/libpd.dylib $APP/Resources/pd 0 /tmp/off.raw
/tmp/probe render $APP/Frameworks/libpd.dylib $APP/Resources/pd 2 /tmp/on.raw
/tmp/probe compare /tmp/off.raw /tmp/on.raw
```

Each `render` takes about 14 seconds. It also prints how long the callbacks
took and, on Windows, the priority each thread really got.

## add-synth-workers.py

Puts `synth-workers.h` into a copy of Faust's `puredata.cpp`, for
`build-windows.bat`. The other build scripts do it with awk.

## limiter-probe

Checks the guarantees `src/app/Source/SafetyLimiter.h` claims. It compiles that
header on its own -- no JUCE, no libpd, no audio device, no patch -- so it runs
anywhere in under a second and is suitable for CI as-is.

```bash
cd src/tools
clang++ -std=c++17 -O2 -Wall -Wextra -I../app/Source limiter-probe.cpp -o /tmp/limiter-probe
/tmp/limiter-probe
```

`g++` with the same flags works too, and is what to use on Linux.

Exit status is 0 only when every check passes.

### What it establishes

- **The ceiling holds on hostile input.** A 440 Hz sine at +8.9 dBFS, a step
  from silence straight to +12 dBFS, isolated +21.6 dBFS impulses with nothing
  to warn of them, uniform noise at +14 dBFS, constant DC at +9.5 dBFS and a
  slow ramp to +20 dBFS all come out at or under −1.00 dBFS.
- **It is transparent below the ceiling.** Material under −1 dBFS comes out
  with every float bit identical, merely delayed -- so the limiter cannot be
  colouring anything in normal use.
- **Latency is exactly the 128 samples it reports**, and the impulse comes out
  at its original amplitude.
- **Stereo pairs share a gain** (a peak on channel 1 ducks channel 2 by the
  same factor, to the last bit), **and separate stems do not** (a peak on
  channel 9 leaves channel 10 untouched).
- **Release runs at about the configured rate**: 7 dB of reduction recovers in
  178 ms against the 175 ms that 40 dB/s predicts, and not instantly.
- **The output does not depend on the device's block size**: block sizes of 1,
  7, 32, 64, 100, 128, 480, 512 and 1024 all produce identical samples.
- **NaN and infinity are replaced with silence and counted**, and the gain is
  not poisoned afterwards.
- **Switched off it is a true bypass**: input passes through untouched,
  overshoot included, and it reports zero latency.
- **The reduction report is usable as a meter**, and reading it clears it.

33 checks as of 9 November 2026, all passing -- and passing identically on
clang 17/arm64 (macOS) and g++ 13/x86_64 (Linux): same ceiling to six figures
(0.891251), same linked gain (0.297084), same release time (0.1778 s). Worth
knowing, because the guarantee rests on float arithmetic in a gain ramp.

### Checked against the real engine as well

The unit checks above use synthetic signals. The limiter has also been run
inside the built plugin through `plugin-probe`, which renders the real
`_main.pd` and the real Faust synth with no audio device (one synth instance,
MIDI IN on, volume and master at 1, a 22-note stack):

| limiter | ceiling | peak |
| --- | --- | --- |
| `FORMULS_LIMITER=off` | -- | 0.348509 |
| on | -1 dBFS (0.891251) | 0.348509 -- identical, so transparent |
| on | -20 dBFS (0.1), forced | 0.100000 -- exactly the ceiling |

The default preset will not reach -1 dBFS from MIDI notes alone (22 stacked
notes peak at 0.3485), which is why the ceiling itself is exercised with
`FORMULS_LIMITER_CEILING_DB=-20` on that material and with the synthetic
signals above. The unmodified test-tone run still prints the documented healthy
`peak 0.099832`, so the limiter changes nothing about normal operation.
