# Pitchshift: why `ef.transpose` sounded like ring modulation, and what replaced it

18 Dec 2026. Measured against `src/faust/ffx.lib` as of `main` `cd4db22`
(the shifter it replaced was unchanged up to `13b7a8e`). All numbers are from offline renders at 48 kHz,
100 % wet, on this Mac. Nothing here was measured on the N97.

## What is wrong with `ef.transpose(1024, 512, pit)`

It is a two-head delay-line shifter. The read point sweeps a 1024-sample
window, and each wrap crossfades to a second head 1024 samples further back.
For almost every input frequency, those two heads are out of phase. So:

- **The target pitch is never produced.** A 220 Hz sine shifted +12 (target
  440 Hz) comes out as lines at 407.5 and 454.5 Hz. The 454.5 Hz line is the
  strongest, and there is nothing at 440.
- The lines sit on a grid spaced |1−r|·SR/1024 apart: **46.9 Hz at +12**, 23 Hz
  at +7 and −12. Each harmonic of a saw lands at a different offset from its
  target, so the output is inharmonic. That inharmonicity is the ring-mod
  sound.
- Pitch error on the strongest partial is 15–92 cents, and the envelope has
  8–17 % tremolo at the grid rate.

A longer window (`ef.transpose(4096,2048)`) only shrinks the grid. Errors are
still up to 66 cents, the tremolo is 11–20 %, and the −12 attack stretches to
81 ms.

## The replacement: pitch-synchronous granular shifting

Use the same delay-line idea, with three changes:

1. **The grain length is a whole number of periods of the synth's carrier**
   (`oscfreq`). The four heads sit m periods apart, so they always read the
   same point of the waveform, and every crossfade is between identical
   signals. No phase cancellation means no sidebands.
2. **Four Hann-windowed heads instead of two linear ramps.** This stays smooth
   when the input isn't exactly periodic (chords, FM at odd ratios).
3. **Each head latches the grain length while its gain is zero.** A new note
   then never makes a head jump. Without the latch, note changes clicked
   louder than the input's own step (worst frame −16 dB vs −25.6 dB). With
   it, they stay at −24 to −28 dB.

`f0` costs nothing to get. Faust merges identical widgets, so declaring
`hslider("oscfreq",0.001,0.001,22050,0.001)` in `ffx.lib` reads the synth's
slider (checked: the compiled `formuls.dsp` JSON has one `oscfreq` widget).
There is no change to `process`, the Pd patch or the OSC namespace.

The code is the `PITCHSHIFT` block of `src/faust/ffx.lib`. The full
`formuls.dsp` compiles with it, and a macOS app built with `build-macOS.sh`
was checked to carry it: its `formuls~.pd_darwin` makes 16 `cos` calls in
`otool -tv`, against 8 for a build of the old shifter.

## Results (through the real `ffx.lib`, old → new)

Saw at `oscfreq`. Each cell is SAR dB / pitch error in cents / envelope
modulation %. SAR is the energy at the correctly shifted partials versus
everything else; higher is better.

| f0 | −12 | −7 | +4 | +7 | +12 |
|---|---|---|---|---|---|
| 110 old | −7.8 / +29 / 8.6 | −6.9 / +40 / 14 | −2.3 / −54 / 16 | −7.9 / +55 / 9.3 | −8.9 / 0 / 3.2 |
| 110 **new** | **41.8 / 0 / 0** | **41.5 / 0 / 0** | **38.3 / 0 / 0** | **35.3 / 0 / 0** | **30.3 / 0 / 0** |
| 220 old | −7.8 / +29 / 7.7 | −5.9 / −57 / 14 | 2.5 / +23 / 15 | −8.0 / +37 / 10 | −9.8 / +53 / 1.4 |
| 220 **new** | **35.1 / 0 / 0** | **35.1 / 0 / 0** | **34.0 / 0 / 0** | **30.4 / 0 / 0** | **27.1 / 0 / 0** |
| 440 old | −8.0 / +29 / 11 | −3.5 / +35 / 16 | −2.5 / −15 / 17 | −8.5 / −24 / 12 | −13.5 / −36 / 1.1 |
| 440 **new** | **30.8 / 0 / 0** | **30.8 / 0 / 0** | **29.3 / 0 / 0** | **27.3 / 0 / 0** | **23.7 / 0 / 0** |

("0" cents means within ±0.1.)

Harder inputs (SAR dB at +7 / +12 / −12, harness versions):

| input | current | new (GMIN 512) | new (GMIN 1024) |
|---|---|---|---|
| equal-tempered triad, f0 = root | 2.5 / −2.1 / 2.3 | 7.4 / 6.7 / 11.3 | 15.7 / 9.3 / 14.6 |
| inharmonic partials (1, 2.76, 5.40 × f0) | −4.0 / −4.0 / −4.0 | 9.9 / 9.9 / 9.9 | 11.4 / 11.4 / 11.4 |

Attacks, from the plucked melody (10–90 % rise / time to peak, ms):

| | dry | current | new GMIN 512 | new GMIN 1024 | long window |
|---|---|---|---|---|---|
| +7 | 2.2 / 2.9 | 15.3 / 20.2 | 14.6 / 23.2 | 27.7 / 40.6 | 2.0 / 68.4 |
| −12 | 2.2 / 2.9 | 13.3 / 27.5 | 18.5 / 27.0 | 20.1 / 38.3 | 81.4 / 94.8 |

**`GMIN = 512` is the default in the patch.** It matches the current shifter's
attacks. 1024 is cleaner on chords but softens attacks; it's a one-line
change.

CPU on this Mac: 6.2 → 17.5 ns/sample per instance, so about +0.05 % of a
core each, or +0.3 % for six instances. **This is not measured on the N97**,
where formuls already uses ~82 % of one core. Measure it there before merging.

## Listen

Audio examples (not committed; render them with `tools/`): dry, `1-current`, `2-longwindow` and `3-pitchsync` (GMIN 512) for
plucks (+7, −12), a sustained saw stepping notes (+12), a triad (+7) and a
steady saw (+7). The files are mono, 48 kHz, 100 % wet, peak-normalised. I
haven't listened to them. The verdicts above are from measurements only.

## Limits of the new shifter

It is exact only when the input repeats at the period of `oscfreq`. It
degrades gracefully otherwise, never below the current shifter in any test
here, but it does degrade:

- **Chords from overlapping ADSR voices** (20-voice polyphony). `oscfreq` is
  the latest note, so other notes aren't period-locked (see the triad row).
- **FM at non-integer ratios, `extmodulation`, noise.** These behave like the
  inharmonic row. FM at a simple ratio p/q is periodic at `oscfreq/q`, so
  passing that instead would make it exact again. Not done here.
- **`oscsliderange` glides.** The ramp isn't in `oscfreq`, so during a slide
  the period is slightly wrong. A future step is to export the synth's
  instantaneous carrier frequency from `fs.synth` and use that.
- **Effect order.** If chorus or delay are moved ahead of pitchshift, the
  input stops being strictly periodic.
- **At `pitchshift = 0`,** the four heads sit still at m-period spacing.
  That's transparent for periodic input but a comb filter for inharmonic
  input.
- Lagrange-3 reads left images at 23.4–23.9 kHz, 53–62 dB down. The patch
  uses linear `de.fdelay` reads, same as the current shifter, which were
  cleaner and 30 % cheaper.

## Follow-up: the two papers (18 Dec 2026)

**Rai & Barkana, "Analysis of three pitch-shifting algorithms"** compares a
phase-locked phase vocoder, PitchshiftOcean and WSOLA. It uses only coarse
features (ZCR, centroid, spread, flatness, tonality, harmonic ratio). Nothing
in it measures pitch accuracy or sidebands, and it reaches no quality verdict.
Of its three methods, only WSOLA is time-domain, and it splices at points of
waveform similarity. The pitch-synchronous shifter does the same thing using
the known period instead of a search. The other two are STFT-based. The paper
adds no new direction.

**Juillerat et al., "Low latency audio pitch shifting in the time domain"
("Rollers")** uses a bank of log-spaced IIR band-passes with a single-sideband
frequency shift per band of (r−1)·f_centre. It runs sample by sample in Faust
with no grains. I built it, and a variant that follows the paper's own future
work. The variant shifts each band by its measured instantaneous frequency:
take the analytic signal's per-sample phase step, multiply it by r and
accumulate. This is "PM" below. Bands are cascades of complex one-poles, so
each band's output is already analytic and no separate Hilbert transform is
needed.

SAR dB at −12/−7/+4/+7/+12. Attack is 10–90 % rise / time to peak in ms on the
plucks at +7 (dry 2.2 / 2.9). CPU is per instance on this Mac.

| | saw 220 | ET triad | inharmonic | attack +7 | ns/sample |
|---|---|---|---|---|---|
| current (`ef.transpose`) | −8/−6/3/−8/−10 | 2/4/8/3/−2 | −4 throughout | 15.3 / 20.2 | 11.7 |
| **pitch-sync (adopted)** | 35/35/34/31/27 | 11/8/8/7/7 | 10 throughout | 14.6 / 23.2 | 23 |
| Rollers, 100 bands, 4-pole, ½-spacing | 11/12/16/10/6 (10–12 % tremolo) | 9/12/16/8/7 | 15/17/22/15/8 | – | 807 |
| PM, 100 bands | 39/29/30/29/25 | **21/21/21/19/18** | **92/89/90/89/76** | 47.7 / 57.2 | 804 |
| PM, 64 bands | 31/25/27/25/23 | 18/19/18/15/13 | 87/85/87/85/72 | 40.0 / 56.9 | 503 |
| PM, 48 bands (50 Hz–16 kHz, 3-pole) | 26/22/21/22/22 | 14/13/13/13/11 | 63/61/58/60/49 | 31.5 / 37.5 | 351 |

What this shows:

- **Rollers as published doesn't fix the problem.** Partials that miss a band
  centre are detuned, and partials in a crossover beat, giving about 10 %
  tremolo. That's the same complaint as now. With wider, shallower bands it
  was worse: 20–35 % tremolo, SAR around 0 dB.
- **PM is the best-quality method tested on chords and inharmonic sounds**,
  and it needs no `oscfreq`. Pitch error is 0 cents in every case. Bands have
  to be steep: with 2-pole, full-spacing bands, overlapping bands' copies of
  one partial cancelled, down to −2 dB SAR on a sine at +12.
- **It costs 15–35× the pitch-sync shifter** (351–804 ns vs 23 ns). Six
  instances of PM48 would take about 10 % of a Mac core. The N97 already runs
  formuls at ~82 % of one core. This was not measured there, but it is
  unlikely to fit.
- **It smears attacks more as band count rises**, because narrow low bands
  ring (the paper's "resonance"). PM48 is roughly level with the current
  shifter at −12 (23.7/26.7 ms) and softer at +7.

**Verdict.** For formuls' main case, one synth note at a time, the
pitch-synchronous shifter stays the right choice. It's
better on single notes, has sharper attacks and costs a fraction of the CPU.
PM is the only thing in either paper that does better, and only on chords and
inharmonic FM. It would be worth revisiting as a second "poly" mode only if
N97 measurements show the headroom. `tools/PM48.dsp` and `tools/R100s.dsp` render them.

## Considered, not built

- **Phase vocoder.** This gives the best polyphonic quality, but Faust
  computes sample by sample, and an STFT there is awkward and expensive. Not
  attempted. formuls already has a Pd one
  (`src/pd/audioabstractions/f.audio.spectralpitchshift~.pd`), and the
  Shifting plugin uses the same design.
- **Single-sideband frequency shifting** (Hilbert pair). It moves every
  partial by the same number of Hz, so it is inharmonic by design. It's a
  different effect, not a fix.
- **Transposing each voice's oscillator.** This is exact even for chords, but
  roughly doubles oscillator cost. It would also bypass any effect placed
  before pitchshift in the reorderable chain.
- **f0 tracking inside the effect** (autocorrelation or WSOLA splice search).
  It would work without `oscfreq`, but needs hundreds of lag correlations per
  sample for sample-accurate splices. It's not worth it when the synth
  already knows its frequency.

## Reproduce

`tools/`: `arch.cpp` (offline render harness), `src.lib` (test signals),
`shifters.lib` (all candidates), `analyse.py` (SAR, cents, envelope
modulation, ns/sample) and `clicks.py` (note-change clicks).

```bash
faust -i -a arch.cpp -I . X.dsp -o X.cpp && c++ -std=c++17 -O2 -I/opt/homebrew/include X.cpp -o X
python3 analyse.py A,B,E4    # each X.dsp is: S = library("src.lib"); H = library("shifters.lib"); process = S.src : H.<candidate>;
```
