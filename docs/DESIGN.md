# Design notes

## Why everything is inside the loop

Mimeophon-style delays put Color and Halo in the feedback path so that each
repeat is a little more processed than the last. Resonata does the same and puts
the resonator there too: every repeat excites it again, and the part of each
repeat that sits on the resonator's pitch is fed back more strongly than the
rest.

## The Rings models

`third_party/mi` holds the real Rings code: `rings::Resonator` (the modal body,
up to 64 band-pass modes whose spacing is set by STRUCTURE via Rings' stiffness
table) and `rings::String` (the Karplus-Strong string with Rings' damping and
brightness filters, and optional dispersion / curved-bridge non-linearity).
`src/dsp/rings_body.h` wraps them into three models and reimplements the small
part of Rings' `Part` class that tunes the sympathetic strings (the interval
lattice, detuned copies, per-string damping) and low-passes the input according
to BRIGHTNESS. POSITION is fixed in `config.h`. REPEATS doubles as DAMPING: the
more repeats, the longer each one rings.

## The resonator in the loop

A resonator this sharp has no single right level. A string that rings for two
seconds has a gain of a few hundred at its fundamental and well under one for a
drum hit. An earlier version scaled the body to a fixed peak gain and blended
it with the echo; simulation showed the result was nearly inaudible on ordinary
echoes and only droned when pitch and delay time happened to agree. The current
design uses the body's output twice, scaled differently, and tunes the delay to
it.

### 1. What you hear: the send

The body's output is scaled so that, for broadband input, it comes out at the
level of the echo that excited it, and is added to the wet signal under Rings'
own output limiter. The scale comes from the model's noise gain, worked out
every block:

- **Modal:** a mode with amplitude a, quality Q and frequency f passes
  `a² Q f` of white noise (its bandwidth is `(π/2) f / Q`), times what the
  input low-pass leaves at f. Overlapping modes add partly in phase; a factor of
  the square root of bandwidth over spacing matches measurements.
- **Strings:** a Rings string is `y = g(F) (x + y[n − N])`, since its input goes
  through the damping filters too. Its noise gain is the average of
  `g² / (1 − g²)` over frequency, with `g(F)` rebuilt from the formulas
  `String::ProcessInternal` uses. Strings within 10 cents of each other add
  coherently.

`make test` checks the result stays within 8 dB of the target over pitch,
damping, structure and brightness; the limiter takes care of the rest.

### 2. What goes round: the band

Scaled instead by one over its largest steady-state gain, the body is a
band-pass that passes its strongest resonance at exactly 1. That band is taken
out of the plain feedback path and put back after COLOR and HALO with a gain of
`kResoLoopGain` (1.3):

    loop = HALO(COLOR(taps − band)) + 1.3 × band

So content on the resonance sees a loop gain of REPEATS × 1.3 and everything
else sees plain REPEATS, as it would with no resonator. The band is handled in
mono: the body's left and right outputs are large, differently phased halves of
one signal, and returned separately they leak through the left/right
differences of the diffusers and add gain (measured: the drone then started as
low as REPEATS 0.5).

The largest gain needs care:

- **Modal:** the gain at each mode's frequency counts every other mode's
  contribution there. At a low note dozens of broad upper partials overlap.
- **Strings:** `g / (1 − g)` at the fundamental; coherent groups summed.
- **Both:** weighted by the filters in front of the body (below).

### 3. Tuning the delay to the resonator

A delay loop only reinforces frequencies that fit a whole number of times into
the delay. A two-second ring is under 1 Hz wide; the loop's own modes are
`1 / time` apart, 7 Hz at 140 ms. Left alone they rarely meet, which is why the
drone used to be hit and miss.

So the delay time is rounded to a whole number of periods of the resonator
(`DelayEngine::Align`). The shift is at most half a period: 7.6 ms at C2,
0.24 ms at C7. Free-running, the tape glide simply ends on the rounded value;
synced to a clock, each tap is rounded. In the SHORT zone the steps are large
compared with the delay, so TIME moves through the note's subharmonics.

That needs the resonator's true frequency to a fraction of its width:

- **Modal, harmonic STRUCTURE:** tuned to the fundamental, and every partial
  lines up. Otherwise tuned to the strongest mode at or below 4 kHz.
- **Strings:** not the nominal pitch. Rings shortens its delay line by the
  delay it expects from the damping low-pass, from a table for the ideal
  filter. The real filter's cutoff is capped under Nyquist, where it delays far
  less, so bright or long-ringing strings are up to 8 cents sharp. The wrapper
  solves for the period at which line, FIR and the real filter add up to a
  whole turn. Measured resonances then sit within half a cent of the prediction.
- **String with dispersion:** the allpass moves the pitch in a way that is not
  modelled; the delay is tuned to the nominal note and the drone is unreliable.

### 4. Filters in front of the body

Anything between the taps and the body shifts the phase of the returned band
against the echo it is subtracted from, so the notch stops being a notch. The
filters are therefore few, their effect at the tuned frequency is small, and
`Align` takes their phase out.

- **High-pass.** A string is a comb, and a comb resonates at 0 Hz too. For high
  strings that resonance is far stronger than the musical one and produced a
  20 Hz rumble in simulation. The body's input is high-passed (two one-poles);
  the wrapper asks for a corner high enough to keep what gets through under
  half the wanted resonance, up to a tenth of the pitch, and counts the
  remainder in the peak.
- **Low-pass.** Rings low-passes external input according to BRIGHTNESS; that
  is much of why it sounds pitched rather than noisy. The same curve is used,
  but never below 12 times the tuned resonance (phase) and never above 5 kHz
  (stiff modal settings have their sharpest modes near 20 kHz and the loop
  would lock onto those).

### What simulation shows

Drum-like noise hits, three delay times unrelated to the pitch (37, 140 and
430 ms), nine pitches from D2 to D6, four STRUCTURE and four HALO settings.
"Sustains" means the level 10 to 12 s in is at least 70 % of the level at 5 to
7 s.

| REPEATS (Regen knob) | Modal | Sympathetic | String |
| --- | --- | --- | --- |
| 0.50 (43 %) | 0 % | 0 % | 0 % |
| 0.58 (50 %) | 0 % | 1 % | 0 % |
| 0.65 (57 %) | 1 % | 14 % | 1 % |
| 0.80 (70 %) | 70 % | 68 % | 94 % |
| 0.92 (80 %) | 92 % | 93 % | 100 % |

The theoretical start is REPEATS 1 / 1.3 = 0.77. Below it the plain path can
add to the return on the skirts of a resonance (worst case √(1 + 1.3²) = 1.64),
which is where the early cases come from; they need HALO engaged. The misses at
0.92 are mostly the modal model at inharmonic STRUCTURE settings (0.5 and
above): harmonic settings lock in 100 % of cases there. Above REPEATS 1.0 the
plain loop sustains by itself.

On ordinary echoes (REPEATS 0.6, one drum hit, A3), the share of each echo's
energy on the note's harmonics:

| Echo | Plain delay | Modal | Sympathetic strings |
| --- | --- | --- | --- |
| 1 | 1 % | 12 % | 57 % |
| 3 | 1 % | 41 % | 88 % |
| 5 | 2 % | 77 % | 96 % |

Known weak spots: the modal model with STRUCTURE fully left (partials bunched
together) at the very lowest REPEATS has a larger gain than estimated, where it
does not matter; and all of this is simulation, not listening.

## The delay core and what was taken from Beads

Beads' delay mode is built from four pieces. Three are here unchanged:

- `DelayClock` follows taps and clock pulses. It averages the beat, ignores
  jitter under a millisecond, and when the tempo really changes it keeps both
  the old and the new interval alive and crossfades between them.
- `Tap` reads one delay tap from the memory with Hermite interpolation.
- `WowAndFlutter` is the tape modulation from Beads' lowest quality setting.

The fourth, `DelayController`, is not: it is written around Beads' own Seed,
Density, Time and Shape controls and its slicing behaviour when frozen. What
Resonata needs from it is one idea, ported in `delay_engine.h`: when synced, the
knob position selects two neighbouring clock ratios and a crossfade squeezed
into a narrow band between them, so stepping through ratios crossfades rather
than bends. Beads' `DelayLine` is tied to its banked 8/12/16-bit memory, so the
delay memory is a plain float buffer in SDRAM (`stereo_line.h`) that offers the
read call `Tap` expects.

That gives two behaviours for time changes:

- **Free-running:** the read position is slew-limited to `kTimeSlewPerSample`
  (1.0 sample per sample, i.e. between a full stop and double speed) and then
  smoothed with a one-pole. Small knob moves warble like a tape machine; a zone
  switch glides for a few seconds. No crossfading, so no clicks, at the cost of
  occasional reversed-sounding sweeps during big jumps.
- **Synced:** up to four taps are alive at once (old/new beat × two ratios),
  each with a gain; normally only one is audible.

The engine reads a whole block before writing it back, so each tap is read
`i` samples closer for sample `i` of the block, and the shortest delay is one
block plus a margin.

## HALO: diffuser, then reverb

The left half of the knob fades in four allpass filters per channel. From 40 %
upwards the reverb shared by Rings, Clouds and Elements is blended into the loop
on top, with its decay rising from 0.35 to 0.65.

A reverb inside a delay loop is a gain element with thousands of narrow peaks.
With its stock input gain the tank's largest gain is 6 to 10 for these decay
settings and far more at low frequencies, where the tank builds up. Two
measures keep that predictable:

- a 120 Hz high-pass on the send removes the low-frequency build-up;
- the send is scaled every block by `kReverbPeakGain / peak(decay)`, where
  `peak()` is a fit to the measured maximum of `|H_L + H_R|`, so the largest
  gain is the same for every decay setting.

`kReverbPeakGain` (2.8) was then chosen by measurement: with HALO full and no
resonator, a noise burst sustains from REPEATS ≈ 0.75 to 0.81 depending on delay
time. `make test` checks that the
peak stays under its ceiling and that the wash dies at 0.6 and sustains at 0.95.
The reverb's average gain is well below its peak, so at moderate REPEATS turning
HALO up makes repeats fade into the wash sooner; that is the intended trade.

The reverb is on the plain path only. The band the resonator takes out and
returns goes around it, so HALO does not weaken the drone, and a wash can
sustain alongside it.

## The shift layer

`panel_logic.h` holds all panel behaviour and has no hardware access, so the
host tests drive it directly. FSU has three jobs: two short presses tap a tempo,
holding it freezes the loop, and while it is down every knob but Dense edits a
second setting: wow-and-flutter (Size), chorus/ensemble (Index), depth (Speed),
Rings POSITION (Tone), ring level (Blend) and ring time (Regen).

Ring level moves the wet signal from plain echo only, through the default
balance, to resonator only. It does not touch the loop, so the tipping point
stays where it is. Ring time is an offset added to the ring time REPEATS gives,
clamped to the same range as before, so it cannot make the resonances narrower
than the loop tuning was tested for. The sympathetic strings' spread of ring
times (later strings ring longer) moves with it. `make test` checks that the
drone locks and the loop fades at both ring-time extremes.

POSITION changes which modal partials ring, and with that the body's largest
gain; the figures the wrapper reports already follow it, and `make test` checks
that the drone still locks and fades at POSITION 0.05, 0.5 and 0.95.

The knobs are plain potentiometers, so after a shift edit the knob no longer
sits where its main function was left. The main value therefore stays parked
until the knob returns to within `kShiftPickup` of it. A knob that was not
moved by more than `kShiftEngage` while FSU was down is not parked at all. The
Versio sums CV into the same reading as the knob, so CV at those six jacks is
indistinguishable from turning the knob while FSU is held.

Tap tempo ends when the zone switch is flipped; clock sync ends when the clock
stops for four beats. While a clock is present taps are ignored.

## Stability

The loop never divides by anything and every path is bounded:

- a soft limiter (linear below 0.8, tanh above) on what is written back, and
  another on the wet signal after the resonator's send is added,
- Rings' own limiter on the send,
- an always-on 18 Hz high-pass and 17 kHz low-pass inside the loop,
- allpass diffusers (unity magnitude by construction),
- REPEATS capped at 1.15.

`make test` runs 6 s of full-scale noise at maximum REPEATS and HALO with each
resonator mode and asserts the output stays finite and below the limiter ceiling.

## Not done yet / ideas

- Mimeophon's **Flip** (reverse playback) and **Micro/Macro** zone switching.
- Storing the shift-layer settings in QSPI flash so they survive power-down.
- Beads' second delay tap at 0.77× and its tap-envelope shapes.
- Clouds' pitch shifter in the loop for a shimmer mode.
- Stereo cross-feed in HALO for ping-pong behaviour.
- A pitch-quantiser scale other than chromatic (or an unquantised option by CV).
- One shift-layer slot is left, on Dense. Candidate: the reverb's decay,
  independent of its amount.
- Modelling the dispersive string's pitch so the optional STRING model drones
  as reliably as the others.
- Flash is 96 % full. The next feature probably needs the Daisy bootloader
  (`APP_TYPE = BOOT_SRAM`), or the libm calls in the wrapper replaced by
  stmlib's approximations.
- Rings' internal exciter / strum (the FSU jack could pluck the body).
- A SKEW (L/R time offset) control if a knob can be found for it.
- Save settings (e.g. last tap tempo) to QSPI flash.
- Measuring real CPU load on the Seed with `System::GetUs()`. The heaviest
  setting is MODAL (60 modes, plus a 60 × 60 gain estimate every fourth block)
  or STRINGS (8 strings) with HALO in its reverb half and the ensemble on. It
  has not been measured on hardware; lower `kRingsModes` / `kRingsStrings` in
  `config.h` if it ever stutters.
