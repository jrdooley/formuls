# efficiency-dev: what changed, what it bought, and what is left on the table

> Follow-up: `automater-modulation.md` covers the automaters' cost while chaos, LFO
> and playback are *running*.

Branch: `efficiency-dev`, cut from `juce-port`. Six code commits, each independently
verified. Nothing here changes what the instrument does — the two changes that
alter any number at all are quantified below.

## Where the time actually went

Sampled the running patch (`sample`, 20 s, DSP on, three paired runs), and
normalised each run by its own non-idle work so the scheduler's slack cancels:

| | share of all non-idle CPU |
|---|---|
| `formuls~` synth (compute + its libm calls) | **50%** |
| everything else in Pd (message dispatch, `lop~`, `throw~`/`catch~`, …) | ~35% |
| master-bus effects (reverb, OTT, repeater, limiter, widener, digitaliser) | ~7% |

The synth was half the machine. Separately, with DSP **off**, the patch still
burned 17.4% of a core doing nothing but housekeeping — that turned out to be
the two master throttles fanning out to 427 automater instances.

## The five commits

**1. `faust:` per-voice `powf`/`sinf`/`tanhf` removed.**
Each of the 20 voices ran three `powf()`, one `sinf()` and one `tanhf()` on every
sample. Now: `x^2.7` is a 1024-point interpolated table, used by the ADSR curve
here and by the pitch-slide envelope in commit 6;
`pow(2, oscsliderange)` moved to before its sample-and-hold so Faust hoists it to
control rate (bit-exact); `sin(pi*x)` and `tanh(100*sin(pi*x))` are tables in
`fosc.lib`. Per-sample calls: `pow` 66→28, `sin` 24→5, `tanh` 22→2.

**2. `pd:` automaters read the master throttles directly.**
Each 100 Hz tick previously ran ~10 message dispatches per automater —
`r master-param-update-throttle` → message box → `t a` → `spigot` → outlet →
23-selector `route` → `s $0-…` → `r $0-…`. The three consumers now bind the
global symbols directly. (Since Dec 2026 each synth has its own clock instead:
see "Staggered clocks" in [automater-modulation.md](automater-modulation.md).)

**3. `pd:` the automater LFO runs at control rate.**
It generated its waveform with `osc~` and read it with `snapshot~` on a throttle
tick — 48000 samples a second computed so that 100 could be looked at, ×427.
Replaced with a phase accumulator clocked by the same throttle.

**4. `pd:` broken objects and the dead branches they fed.**
433 "couldn't create" errors on every start, from two objects someone disabled by
typing a hyphen in front of the class name. Startup console: 876 lines → 10.

**5. `pd:` the automation playback clock binds the throttle directly.**
The last big relay: every automater built a `paramthrottle bang`, `f.seq.record`
matched it *last* of 15 route selectors, and it ended at a spigot that is shut
unless automation is playing back.

**6. `faust:` the pitch-slide curve uses the same table.**
Was option A below, applied after confirming the endpoints do not move. See
"The pitch slide" under the verification section.

## Results

**Synth throughput** (`faust2bench -vec -lv 0 -vs 4`, the flags `build-macOS.sh`
ships, median of 5):

| | MB/s | vs original |
|---|---|---|
| original | 58.9 | — |
| commits 1-5 | 69.8 | +18% |
| with commit 6 | **74.9** | **+27%** |

**Synth cost inside the running app** (3 paired 20 s profiles, rebuilt external):
share of non-idle work 50.4% → 45.7%, i.e. the synth itself got **17% cheaper**.
libm calls attributable to it: `sinf` 200→**0**, `tanhf` 218→19, `exp2f` 191→20,
`powf` 558→296; **−71% overall**. Commit 6 removes 20 of the remaining 28
per-sample `pow` calls on top of that.

**Idle control-rate CPU** (25 s headless, DSP off, startup subtracted):

| | share of a core |
|---|---|
| before | 17.4% |
| after commit 2 | 7.9% |
| after commit 5 | **3.8%** |
| floor (throttles not running at all) | 1.0% |

**−78%**, and what remains is within 2.8 points of not running the throttles.

**Runtime signal objects**: 2225 → 1371 (−38%). `osc~` 432→5, `snapshot~` 427→0.

**Startup console**: 876 lines → 10.

## How the two behavioural changes were checked

*Faust.* Seven parameter scenarios (ADSR poly, waveshape sweep, sustained mono,
FM + pitch slide, noise, full FX chain, AM sweep) rendered from both versions and
compared: worst case **−74 dB** error relative to signal, RMS envelope agreement
−71 dB or better. Below any plausible audibility threshold.

*The pitch slide.* The one place where the trajectory could have moved. The table
is built by evaluating `x^2.7` at the range ends, so entry 0 is exactly 0 and
entry 1023 is exactly 1, and at those inputs the interpolation fraction is exactly
0. Measured with `tools/pow27_endpoints.dsp`: **`diff=0` at both endpoints**. The
slide therefore still starts at exactly the carrier frequency and still tops out
at exactly `o1f*(1+2^oscsliderange)`. The path between them deviates by at most
7.2e-7 of full scale, which is **0.02 cents** at the widest slide range and 0.0007
cents at the narrowest — some 300x below the just-noticeable difference.

Scenario 4 of the seven below is the only one this changes, and what it changes is
oscillator *phase*, not pitch or level: −28.4 dB sample-domain but −59.1 dB RMS
envelope. The phase offset accumulates during the slide and persists after it,
which is why the sample-domain figure looks large while the sound does not move.

*LFO.* Old and new LFO canvases extracted into standalone patches and driven
identically inside the real `_main.pd` for 5 s: output range identical
(`[0.2273, 0.7726]`), rate identical (4.0 cycles in 5.0 s), and at one tick of lag
the maximum difference is **0.00093** — 0.17% of modulation depth. The one-tick
offset is inherent, because `snapshot~` returns the previous block's last sample.

*Playback clock.* Both deliveries run side by side into identical `[i 0]`→`[+ 1]`
counters for 399 ticks: captured sequences **byte-identical**.

## Options not applied

Ready to `git apply` from the repo root.

### ~~A — tabulate the pitch-slide pow~~ — applied, commit 6
Held back at first because the sample-domain difference looked large. It turned
out to be phase, not pitch: the endpoints are bit-exact and the trajectory moves
by 0.02 cents. Since the 2.7 exponent was chosen by ear rather than derived, that
is far inside the tuning resolution. Worth **+7%** on top of commits 1-5.

Two sqrt-only alternatives were measured and rejected. Exponents built from
halvings need no table at all and also keep the endpoints exact, but they bend the
curve enough to be re-tuning the slide by ear afterwards, for about 3% more:

| | MB/s | worst pitch offset, widest slide range |
|---|---|---|
| `x^2.7` tabulated (shipped) | 75.3 | 0.02 cents |
| `x^2.6875`, 4 sqrt | 77.4 | 22.6 cents |
| `x^2.75`, 2 sqrt | 77.5 | 85.1 cents |

### B — `option-B-polyphony-12.patch`
`POLYPHONY` is 20. Every voice is computed on every sample and then multiplied by
`poly(i,c)`, which is 0 for all but the current voice unless the *polyphonic*
checkbox and the ADSR are both on — so in three of the four modes 19 of 20 voices
are computed and thrown away. Faust cannot skip them; only the constant can change.

| POLYPHONY | MB/s | CPU per instance | ×6 instances |
|---|---|---|---|
| 20 (current) | 72.7 | 1.50% | 9.0% |
| 16 | 86.0 | 1.26% | 7.6% |
| 12 | 104.6 | 1.04% | 6.3% |
| 8 | 135.3 | 0.81% | 4.9% |

The patch sets 12. The audible cost is how many releasing voices can overlap, so
it depends on your longest release against your fastest retrigger — a judgement
about the instrument, not about the code.

### C — `option-C-wire-up-automater-trig.patch`
A live bug, not an optimisation. `f.seq.automater` creates
`f.seq.automatermessage $1` with **one** argument, but the abstraction uses `$2`:
`[r $2-trig]` expands to `[r 0-trig]`, a symbol nothing sends. It gates a
`[spigot]` that therefore never opens, so `trig bang` never reaches the automater
from `$1-automater-trig`. Passing `$2` through is what the code looks like it
wants. Left unapplied because it switches on dormant behaviour rather than
speeding anything up, and that is a decision about the instrument.

## Also found, deliberately left alone

- **`f.util.oscinparse`, `ACT_TRIG_MOD_CHAOS_LFO`**: five `[sel 1]`→`[pipe 30]`
  chains, of which three have no output connection. Two of five being wired looks
  like an edit that stopped halfway rather than dead code, so it is reported
  rather than removed. Runtime cost is negligible.
- **`f.seq.record` carries a `TEST_UNIT___` panel** — a manual test harness with
  GUI widgets — in all 427 instances, about 7,700 objects. Costs allocation and a
  little load time, nothing per tick. Removing it would lose a development
  affordance for no measurable gain.
- **Master-bus effects are cheap.** Measured individually: reverb 0.46%, repeater
  0.27%, OTT 0.14%, digitaliser 0.06%, widener 0.06%, limiter 0.02% of a core.
  Wrapping them in `switch~` to bypass them would buy ~1% and risk graph-rebuild
  clicks. Not worth it.
- **`fsynth.lib` line 18** wraps the carrier frequency in
  `si.interpolate(adsron)` over a value that `ox()` has *already* selected on
  `adsron` — a genuine double-selection. Removing it measures at 0% and perturbs
  how Faust factors the surrounding expression, so it is left as written.

## A measurement caveat, so nobody repeats the mistake

`pd -nogui -noaudio` **with DSP on is not a valid way to compare DSP cost.** Pd's
polling scheduler spends whatever slack it has spinning, so making the DSP cheaper
shows up as *more* measured CPU. Verified directly: swapping in the faster
`formuls~` raised the number while `faust2bench` showed the same binary 26%
faster. The `dsp=0` runs behave correctly and monotonically and are what the
control-rate numbers above come from; DSP claims come from `faust2bench` and from
`sample` profiles normalised by total non-idle work.

Two smaller traps in the same harness: `[print]` output is swallowed under
`-nogui`, so capture values with `[textfile]` and a `write` message instead; and
piping Pd's console into `head` kills it with SIGPIPE partway through loading, so
redirect to a file.

Tooling to reproduce all of it is in `tools/`.

## Synth workers in the apps and plugins (Dec 2026)

Pd computes its whole graph on one thread. The six synths are the largest part
of it, so they now run on two worker threads (`src/faust/synth-workers.h`,
whose header comment explains the mechanism). They come out 64 samples (1.3 ms
at 48 kHz) later and are otherwise identical, sample for sample. The rest of
the patch stays on Pd's thread. A third worker adds nothing (table below).

| where | on by default | how the workers get real-time priority |
|---|---|---|
| Mac app | with 4 or more physical cores | the audio thread's time constraint, and the device's workgroup |
| Windows app | with 4 or more physical cores | "Pro Audio" in Windows' multimedia scheduler (MMCSS), as JUCE's WASAPI thread |
| Linux app | no; formuls-embedded sets it to 2 | the audio thread's policy and priority (`AudioThread.h`) |
| plugins | with 4 or more physical cores | as above for each system; the host's workgroup for AU only, since JUCE does not pass it on for VST3 |

`FORMULS_SYNTH_THREADS=<n>` in the environment sets the number everywhere, and
`0` switches the workers off, delay included.

**Plugins.** The environment belongs to the host, so the plugins start the
workers with a call (`FormulsEngine::startHosted`). They add the 64 samples to
the latency they report: 192 samples in all. The workers end when the patch
closes, so none is left running when the host unloads the plugin.

**Windows can grant the priority and not give it.** The first thread to ask
for "Pro Audio" after Windows has started also starts its scheduler. A second
one asking at that moment can get -1 for a handle, no error, and ordinary
priority for good. With two threads asking together it happened on 6 of 19
fresh Windows machines on GitHub; asking one at a time, on 0 of 9. So the
workers take turns, look at the priority they have, and ask again if it is
wrong (`joinProAudio`). Testing that needs a fresh machine for each try.

Windows also keeps 20% of CPU time for ordinary programs by default
(`SystemResponsiveness`). Workers that never rest drop to priority 1 for part
of the time: 17% of the readings at full load on a slow GitHub machine. Expect
that near overload, not in normal playing.

**Checks.** `src/tools/synth-workers-probe.cpp` plays the same passage with the
workers off and on and compares them, and checks that the workers end with the
patch. CI runs it on Windows, where it also fails if a worker is not real-time.

CI also loads the plugins in a test host, but **without workers**: GitHub's
machines have fewer than four physical cores, so its log says
`synth workers: 0`. That line looks the same if the plugin cannot find
`formuls_synth_workers_start`. To tell them apart, set
`FORMULS_SYNTH_THREADS=2`, which should give 2 workers and 192 samples. The
plugins of PR #82 were checked that way on Windows (VST3), and with the default
on a 10-core Linux machine (VST3 and LV2) and a Mac (VST3 and AU).

### What it gains

Measure it by where it breaks, not by average time: macOS lowers the clock
until the work just fits the deadline, so a light load hides the gain. Full
patch in a Core Audio callback on an M5 (512 frames, 10.67 ms), six modulated
synths, each callback repeating the work N times, 6 s per run:

| load | no workers: late callbacks | 2 workers | 3 workers |
|---|---|---|---|
| x5 | 14 of 560 | 0 of 563 | 3 of 561 |
| x6 | 229 of 229 | 3 of 560 | 6 of 555 |
| x7 | 249 of 249 | 0 of 563 | 7 of 554 |
| x9 | 218 of 218 | 1 of 561 | 11 of 552 |
| x11 | 191 of 191 | 149 of 444 | 115 of 473 |

At x3, two runs each, the 99th percentile was 7.6 to 8.0 ms with real-time
workers outside the workgroup and 6.0 ms inside it. At x1 the workers lower the
average but not the slowest callbacks.

**Activity Monitor shows more, not less.** Six synths on an M5, in a test host
using the device's workgroup, went from 37% to 54-71% CPU. Instructions rose
7-9%, and the estimated power fell from 351-426 to 259-308 mW: the work
moved to slower efficiency cores, which need longer for it. The app's own
figure rises too.

**On the appliance** (GMKtec G5, N97), images of 27 December, played by hand:

| image | running for | audio thread | each worker | late callbacks | longest (deadline 10.67 ms) | xruns |
|---|---|---|---|---|---|---|
| regular | 36 min | 45.6% | about 40% | 8 | 15.2 ms | 0 |
| uxlog | 47 min | 49% | about 42% | 4 | 13.4 ms | 0 |

No clicks or dropouts were heard on either, and the CPU did not throttle.

**On Windows** the only figures are from GitHub's shared machines, which vary a
lot and are far slower than a real PC. Six synths, average callback without and
with two workers: 23.3 and 10.3 ms, 24.4 and 9.9, 64.1 and 26.6, 39.1 and 18.4.

**Not tested:** the Windows app on a real PC with a sound card, and any plugin
in a real DAW.
