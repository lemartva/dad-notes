#!/bin/sh
# Build the Dad Notes sketch and push it to the panel over Wi-Fi (OTA). Run ./install.sh once first.
#
# The panel only listens for OTA for ~60 s after each wake (every 10 min), so this script builds first,
# then waits for the panel to appear on the network and uploads as soon as its OTA window is open.
# Pressing the BOOT button briefly on the panel wakes it early. (Holding it for 3 s wipes Wi-Fi settings.)
# The computer must be on the same Wi-Fi network as the panel.
#
# Usage:  ./ota.sh              build + wait + upload
#         ./ota.sh --no-build   upload the last build
# Env:    DAD_HOST (default: the name saved by install.sh)   DAD_WAIT_MIN (default 15)
# macOS only for now (uses macOS ping flags).

set -u
ROOT=$(cd "$(dirname "$0")" && pwd)
. "$ROOT/scripts/common.sh"

WAIT_MIN=${DAD_WAIT_MIN:-15}
BUILD="$ROOT/build"
BIN="$BUILD/dad_notes.ino.bin"

[ -s "$ROOT/.ota_password" ] || die "no .ota_password found. Run ./install.sh first (it flashes the panel over USB and sets the OTA password)."
PASS=$(cat "$ROOT/.ota_password")
if [ -n "${DAD_HOST:-}" ]; then HOST="$DAD_HOST"
elif [ -s "$ROOT/.panel_host" ]; then HOST="$(cat "$ROOT/.panel_host").local"
else HOST="dad-notes.local"; fi

ESPOTA=$(ls "$ARDUINO_DIRECTORIES_DATA"/packages/esp32/hardware/esp32/*/tools/espota.py 2>/dev/null | sort | tail -1)
[ -n "$ESPOTA" ] || die "espota.py not found in .arduino/. Run ./install.sh first."

if [ "${1:-}" != "--no-build" ]; then
  VERSION=$(sed -n 's/.*FW_VERSION = "\(.*\)".*/\1/p' "$ROOT/dad_notes/dad_notes.ino" | head -1)
  say "Building Dad Notes v${VERSION:-?} ..."
  mkdir -p "$BUILD"
  [ -f "$ROOT/dad_notes/secrets.h" ] || printf '#define OTA_PASSWORD "%s"\n' "$PASS" >"$ROOT/dad_notes/secrets.h"
  arduino-cli compile --fqbn "$FQBN" --build-path "$BUILD" "$ROOT/dad_notes" >"$BUILD/compile.log" 2>&1 \
    || { tail -n 25 "$BUILD/compile.log"; die "build failed (full log: build/compile.log)."; }
fi
[ -f "$BIN" ] || die "no build found at $BIN"

say "Waiting for the panel ($HOST), up to $WAIT_MIN min. Press BOOT briefly on the panel to wake it sooner."
deadline=$(( $(date +%s) + WAIT_MIN * 60 ))
while [ "$(date +%s)" -lt "$deadline" ]; do
  out=$(ping -c1 -t2 "$HOST" 2>/dev/null) || { sleep 2; continue; }
  ip=$(printf '%s\n' "$out" | sed -n 's/^PING [^(]*(\([0-9.]*\)).*/\1/p' | head -1)
  [ -n "$ip" ] || { sleep 2; continue; }
  say "Panel is up at $ip. Uploading ..."
  sleep 10                                   # the OTA window opens a few seconds after Wi-Fi connects
  for try in 1 2 3 4 5; do
    if perl -e 'alarm 150; exec @ARGV' python3 "$ESPOTA" -i "$ip" -p 3232 -a "$PASS" -t 5 -f "$BIN" >"$BUILD/ota.log" 2>&1; then
      say "Done. The panel is rebooting into the new firmware."
      exit 0
    fi
    say "Attempt $try didn't connect; retrying ..."
    sleep 3
    ping -c1 -t2 "$ip" >/dev/null 2>&1 || break   # panel went back to sleep: go back to waiting
  done
done
die "the panel never opened an OTA window. Last log: build/ota.log"
