# Resonata — custom firmware for the Noise Engineering Versio

A Mimeophon-flavoured stereo delay built from open-source **Mutable
Instruments** parts, with **Rings** living in the feedback path. The actual
Rings resonator models (modal body, sympathetic strings, inharmonic string) are
excited by every repeat, so the echoes ring on the pitch you dial in, and with
REPEATS up the loop sustains a drone on it. The delay time tunes itself to the
resonator to make that reliable.

What comes from where, all vendored from Émilie Gillet's MIT-licensed
[eurorack](https://github.com/pichenettes/eurorack) repository:

- **Rings:** the resonator and string models, plus the chorus and ensemble.
- **Rings / Clouds / Elements:** the reverb in the right half of HALO.
- **Beads:** the tap-tempo and clock follower, the delay taps and the tape
  wow-and-flutter.

Built on [libDaisy](https://github.com/electro-smith/libDaisy) and
[DaisySP](https://github.com/electro-smith/DaisySP). Runs on any Versio module
(they all share the same hardware); the stock firmware can always be restored
from the Noise Engineering customer portal.

> **Status:** runs on a Versio module, and the DSP core is verified by host-side
> tests. The figures quoted below come from simulation; the measurements are in
> [docs/DESIGN.md](docs/DESIGN.md).

A one-page cheat sheet, with a ready-built firmware file to download, is at
[joskedemax.com/resonata](https://joskedemax.com/resonata/).

## Controls

The layout follows the **Desmodus Versio** panel print: each function sits under
the label that means the same, or nearly the same, on the stock firmware.

| Printed on the panel | libDaisy | Resonata | What it does |
| --- | --- | --- | --- |
| Blend | `KNOB_0` | **MIX** | Dry/wet. Same job as on Desmodus. *With FSU held:* ring level. |
| Regen | `KNOB_4` | **REPEATS** | Feedback, 0 to 115 %. Plain echoes run away from about 87 %. With a resonator on, or with HALO full, the loop sustains from about ⅔ to ¾. Also Rings **DAMPING**: the more repeats, the longer each one rings. *With FSU held:* ring time, as an offset to that. |
| Tone | `KNOB_2` | **COLOR** | Tone of the repeats: low-pass to the left, high-pass to the right, flat at noon, as on Desmodus. Also Rings **BRIGHTNESS**. *With FSU held:* Rings **POSITION**. |
| Speed | `KNOB_1` | **RESONATE** | Resonator pitch, C2 to C7, semitone-quantised. CV jack ≈ 1 V/oct (uncalibrated). *With FSU held:* chorus / ensemble depth. |
| Size | `KNOB_5` | **TIME** | Delay time inside the zone (exponential). When synced: clock ratio (1/8 … 4×), crossfading between ratios. *With FSU held:* wow and flutter. |
| Index | `KNOB_3` | **STRUCTURE** | Rings STRUCTURE: modal stiffness (harmonic → bell), string intervals, dispersion. *With FSU held:* chorus (left of noon) or ensemble (right), off at noon. |
| Dense | `KNOB_6` | **HALO** | Left half: allpass diffusion softens the echoes. Right half: the Mutable Instruments reverb blends in and the repeats become a wash, as on Desmodus. |
| LIM / DST / SHM | `SW_0` (top) | **RESONATOR** | LIM = off (plain delay), DST = MODAL, SHM = SYMPATHETIC STRINGS. `config.h` can swap SHM to Rings' inharmonic STRING model. With a resonator on, the delay time is rounded to a whole number of the note's periods (at most half a period away from the knob). |
| BND / LRP / JMP | `SW_1` (bottom) | **ZONE** | BND = SHORT (1.5–60 ms), LRP = MID (60 ms–1 s), JMP = LONG (1–10 s). |
| FSU button | `tap` | **TAP / HOLD / SHIFT** | Two short presses: tap tempo (flip the BND/LRP/JMP switch to return to free time). Held > 0.35 s: freeze the loop, like FSU on Desmodus. While it is down, every knob except Dense edits the shift layer. |
| FSU jack | `gate` | **CLOCK** | Clock in. TIME becomes a ratio of the beat for as long as the clock runs. |
| CV jacks | — | — | Each is summed with the knob of the same printed name. |

The knob indices and "`SW_0` is the top switch" agree with other open-source
Versio firmwares. The toggles are read as left / centre / right = first /
second / third printed label. If a control behaves differently on your module,
the hardware test build (`make HWTEST=1`, see
[docs/FLASHING.md](docs/FLASHING.md)) shows which is which, and the `Knob` and
`Toggle` enums in `src/controls.h` are the only place to change.

### The shift layer

Hold FSU and turn any knob except Dense to reach six extra settings. While FSU
is down those knobs stop driving their main function. After you let go, the main
function stays where it was until you bring the knob back to that position, so
nothing jumps. The loop is frozen while FSU is held, which makes the changes easy
to hear. Shift settings are not stored: they return to their defaults at
power-up. CV patched into those six jacks counts as knob movement while FSU is
held.

| With FSU held | Sets | Details |
| --- | --- | --- |
| Size | **Wow and flutter** | Beads' tape modulation, inside the loop, so every repeat wobbles a little more. Off fully left. |
| Index | **Chorus / ensemble** | Left of noon: Rings' chorus, which widens the repeats. Right of noon: Rings' ensemble, which thickens them. Off at noon. On the wet signal only, after the loop. |
| Speed | **Depth** | How deep the chorus or ensemble modulates. |
| Blend | **Ring level** | The balance between the plain echo and the resonator in what you hear. Fully left: plain echo only (the loop still drones if REPEATS is high). Noon: the default. Fully right: resonator only, louder. |
| Regen | **Ring time** | An offset to the ring time REPEATS gives. Noon: none. Left: shorter, down to plucks even in a drone. Right: longer, up to the longest ring even on a single echo. |
| Tone | **Position** | Rings POSITION: where the resonator is struck or picked up. On the modal body it chooses which partials ring: all of them at either end, only every other one at noon, which sounds hollow. On the strings it moves the pickup, a comb-filter sweep that also shifts the stereo image. Starts at 0.3. |

While FSU is down the first LED shows wow and flutter (amber), the second shows
chorus (blue) or ensemble (magenta), and the brightness of the last shows
POSITION. Ring level and ring time have no LED.

Stereo comes from Rings itself: MODAL sends odd partials one way and even
partials the other, the string models do the same with the string and its comb
tap. The two are partly crossed over (`kResoSendWidth`) so that neither side
goes quiet at POSITION settings where one of them is nearly empty. The HALO
diffusers and reverb differ left/right as well.

**LEDs** (left to right): 1 and 2 pulse at the L and R echo rate (cyan = SHORT,
green = MID, amber = LONG, white when synced). 3 glows red with REPEATS and solid
white during HOLD. 4 shows the resonator model in Rings' own colours: green =
MODAL, orange = SYMPATHETIC STRINGS, red = STRING, dim blue = off.

## Signal flow

```
in ─┬──────────────────────────────────────────────────────────────────────────────┬─ dry
    │                                        ┌───────── x 1.3 ─────────┐          ▼
    └▶(+)▶ memory ▶ taps ▶ wow/flutter ┬▶ Rings body ─────────────────┼─▶ send ─▶(+)▶ chorus/ens ▶ MIX ▶ out
       ▲                               └▶(−)▶ COLOR ▶ diffuser ▶ reverb ▶(+)▶ limiter ─┘
       └──────────────────────────────── × REPEATS ─────────────────────────┘
```

- **Time.** Free-running, delay-time changes glide like tape (pitch bends, no
  clicks). Synced to a tapped tempo or a clock, Beads' clock follower tracks the
  beat, rejects jitter, and crossfades to the new delay time instead of bending.
- **Resonator.** The Rings body is excited by the echoes. What it rings at is
  taken out of the plain feedback path and returned with a gain of 1.3, and the
  delay time is rounded to a whole number of the resonator's periods so that it
  comes back in phase. Content on the note therefore builds while everything
  else repeats as usual. Separately, the body's output is brought to the level
  of the echo that excited it and added to what you hear.
- **Halo.** Diffuser and reverb sit on the plain path. The reverb is scaled to
  a known gain, so a full-HALO wash sustains from REPEATS at about two thirds.

In simulation the drone never starts below Regen at 50 %, and from 80 % it locks
in 92 to 100 % of cases across pitch, delay time, STRUCTURE and HALO. The
numbers and the reasoning are in [docs/DESIGN.md](docs/DESIGN.md).

## Building

Requirements: `arm-none-eabi-gcc` (10 or newer), `make`, `dfu-util`.

```sh
git clone --recurse-submodules https://github.com/joskedemax/resonata.git
cd resonata
make -C libDaisy -j8      # once
make -C DaisySP  -j8      # once
make                      # -> build/resonata.bin
make test                 # host-side DSP tests (needs a native g++)
```

Ubuntu/Debian: `sudo apt install gcc-arm-none-eabi binutils-arm-none-eabi libnewlib-arm-none-eabi libstdc++-arm-none-eabi-newlib dfu-util`.
macOS: `brew install armmbed/formulae/arm-none-eabi-gcc dfu-util`.

The firmware fits the Seed's internal 128 KB flash (~95 % used), so no
bootloader is needed. If it ever outgrows that, switch to
`APP_TYPE = BOOT_SRAM` in the Makefile and install the Daisy bootloader.

## Flashing

Short version (details and recovery in [docs/FLASHING.md](docs/FLASHING.md)):

1. Case off, module unscrewed, Eurorack power cable removed from the module.
   Connect micro-USB to the Daisy Seed on the back.
2. Hold **BOOT**, press and release **RESET**, release **BOOT**.
3. `make program-dfu` (or drag `build/resonata.bin` into the
   [Daisy web flasher](https://flash.daisy.audio/)).

## Tuning it

`src/config.h` holds every constant worth tweaking: zone ranges, tape-glide
speed, the resonator's loop gain and send level, its ring-time ranges and input
filters, the reverb's gain, decay range and where on HALO it starts, Rings
POSITION, the clock ratios, shift-layer thresholds, number of modal partials and sympathetic strings, which model the
SHM switch position selects, tap/hold timing, clock ratios. The DSP has no hardware dependencies
and lives in `src/dsp/`, so `make test` catches most mistakes before you flash.

## Layout

```
src/main.cpp              audio callback, LEDs, HWTEST build
src/controls.h            reads the hardware through libDaisy
src/panel_logic.h         panel → parameters: shift layer, tap tempo, clock, hold, zones
src/config.h              tuning constants
src/dsp/delay_engine.h    the stereo loop
src/dsp/stereo_line.h     delay memory, readable by Beads' taps
src/dsp/color_filter.h    COLOR tilt + loop guards
src/dsp/halo.h            HALO: allpass diffuser + the MI reverb, gain-scaled
src/dsp/diffuser.h        the allpass chain
src/dsp/rings_body.h      Rings' three models, their level and tuning figures, stereo split
third_party/mi/           vendored Rings / Beads / stmlib sources (MIT), see its README
tests/host/               native behavioural tests
docs/                     flashing, design notes
```

## License

MIT. libDaisy and DaisySP are MIT-licensed by Electro-Smith; the
`DaisySP-LGPL` folder inside DaisySP is not used by this firmware. The Rings,
Beads and stmlib code in `third_party/mi` is MIT-licensed by Émilie Gillet.
"Mimeophon" (Make Noise) and "Rings" (Mutable Instruments) are product names
used here only to describe the inspiration; this project is not affiliated with
Make Noise, Mutable Instruments or Noise Engineering.
