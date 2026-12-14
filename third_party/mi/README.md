# Vendored Mutable Instruments code

Files in `rings/` and `stmlib/` are from Émilie Gillet's
[eurorack](https://github.com/pichenettes/eurorack) and
[stmlib](https://github.com/pichenettes/stmlib) repositories (MIT license, see
`LICENSE`):

- `rings/dsp/resonator.*`, `rings/dsp/string.*`: the Rings resonator and string models.
- `rings/dsp/fx/`: the reverb shared by Rings, Clouds and Elements, plus Rings'
  chorus and ensemble.
- `beads/dsp/delay_clock.*`, `tap.h`, `fx/wow_and_flutter.h`: the tap/clock
  follower, delay tap and tape wow-and-flutter from Beads' delay mode. Beads'
  `DelayController` and `DelayLine` are not here: the first is bound to Beads'
  own Seed/Density/Time controls and the second to its banked sample memory.

Local changes, each marked with a `// Resonata:` comment:

- `stmlib/stmlib.h`: `IN_RAM` defined empty (no `.ramtext` section here).
- `rings/resources.*`: trimmed to the three lookup tables these models use; the
  sine table is generated into RAM at start-up instead of costing 20 KB of flash.
- `beads/resources.h`, `beads/beads_resources.cpp`: replace Beads' resources with a
  start-up generated sine table (renamed so the object file does not clash).
- `beads/dsp/tap.h`: includes a small `interpolation.h` (the enum lifted from
  Beads' `delay_line.h`) instead of the hardware-specific delay line.
- `rings/dsp/resonator.*`: `ComputeFilters()` also records, for the block it is
  about to render, the largest mode gain and its frequency, the output power for
  white-noise input, and whether the partials are harmonic, so the caller can
  scale the output and tune the delay to it.
- `rings/dsp/limiter.h`: Rings' output limiter, unchanged, used on the
  resonator's send.
- `.cc` files renamed to `.cpp` for the libDaisy build system.
