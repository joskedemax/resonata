#!/usr/bin/env bash
# Flash build/resonata.bin to a Versio in DFU mode.  Same as `make program-dfu`
# but with friendlier messages.
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=build/resonata.bin
[ -f "$BIN" ] || { echo "No $BIN — run 'make' first." >&2; exit 1; }
if ! command -v dfu-util >/dev/null; then
  echo "dfu-util not found. Install it (apt install dfu-util / brew install dfu-util)." >&2; exit 1
fi
if ! dfu-util -l 2>/dev/null | grep -q '0483:df11'; then
  echo "No Daisy in DFU mode. On the Seed: hold BOOT, press+release RESET, release BOOT." >&2
  exit 1
fi
echo "Flashing $BIN ..."
dfu-util -a 0 -s 0x08000000:leave -D "$BIN" -d ,0483:df11 || true
echo "Done. If the module's LEDs came alive, the flash worked (dfu-util's 'get_status' error is harmless)."
