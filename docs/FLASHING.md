# Flashing Resonata onto a Versio

## What you need

- A Versio module (any flavour: Desmodus, Imitor, Electus, Ruina, Ampla, Polydactyl, …).
- A USB cable that fits the Daisy Seed on the back of the module (micro-USB on
  most units).
- `dfu-util` installed, or Chrome/Edge for the
  [Daisy web flasher](https://flash.daisy.audio/) (it replaced the old Web
  Programmer at electro-smith.github.io, which now gives a 404).

## Entering DFU mode

This follows Noise Engineering's own procedure for swapping firmware (see the
"Firmware swapping" section of any Versio manual).

1. Turn off the power to your case and unscrew the module.
2. Remove the Eurorack power connector from the back of the module. USB powers
   the Daisy Seed while you flash.
3. Plug a micro-USB cable into the port on the back of the module (it is on the
   yellow Daisy Seed board) and the other end into your computer. Two small
   buttons sit on the Seed: **BOOT** and **RESET**.
4. Hold **BOOT**, press and release **RESET**, then release **BOOT**. The module
   is now a USB DFU device (`STM32 BOOTLOADER`, `0483:df11`).

When you are done, unplug USB, reconnect the power cable (red stripe to -12 V),
screw the module back in, and power the case up.

Check with `dfu-util -l`.

## Flashing

```sh
make program-dfu
```

This runs `dfu-util -a 0 -s 0x08000000:leave -D build/resonata.bin -d ,0483:df11`.
"leave" makes the Seed start the new firmware immediately. If `dfu-util` says
`Error during download get_status`, ignore it; that is a known quirk and the
flash succeeded if the LEDs come alive.

Or use the web flasher at <https://flash.daisy.audio/>: on its file-upload tab
pick `build/resonata.bin` and flash. Do not flash a bootloader from its
bootloader tab: this firmware runs from the Seed's internal flash and does not
use one.

Linux users without udev rules may need `sudo` for `dfu-util`, or add a rule for
`0483:df11`.

## Hardware sanity pass (do this once)

Build and flash the hardware test:

```sh
make clean && make HWTEST=1 && make program-dfu
```

This is libDaisy's own Versio demo. Each knob/switch changes an LED colour, which
tells you which physical control is `KNOB_0..6`, `SW_0`/`SW_1`, and confirms the
gate input and button work. If your module does not match the table in the
README, edit the `Knob` and `Toggle` enums in `src/controls.h` and the switch
cases below them. Then rebuild the real firmware:

```sh
make clean && make && make program-dfu
```

## Going back to stock

Noise Engineering's firmware swapper on the
[customer portal](https://portal.noiseengineering.us/) reflashes any official
Versio firmware. It does not care what was on the module before. Alternatively,
keep the stock `.bin` if you have one and flash it with `dfu-util` the same way.

## Troubleshooting

- **No DFU device:** not in bootloader mode; redo BOOT/RESET. Try another cable
  (many are charge-only).
- **Flashed but silent, LEDs on:** check MIX (Blend) is not fully CCW, and
  REPEATS (Regen) if you expect repeats.
- **Loud sustained tone or wash:** REPEATS above about two thirds with a
  resonator on, or with HALO full, is designed to sustain. Turn REPEATS (Regen)
  down, or set the top switch to LIM (resonator off).
- **Resonator too quiet or too loud against the echoes:** change `kResoSend`
  and `kResoDry` in `src/config.h`.
- **Pitch bends when turning TIME:** intentional tape-style glide. Shorten
  `kTimeSmoothMs` / raise `kTimeSlewPerSample` in `src/config.h` for snappier
  changes.
