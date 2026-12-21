#!/bin/sh
# Dad Notes installer: from a fresh checkout to a flashed CrowPanel ESP32-S3 5.79" e-paper.
#
#   ./install.sh                 do everything
#   ./install.sh --port PORT     use this serial port instead of auto-detecting
#   ./install.sh --yes           don't ask before starting
#   ./install.sh --dry-run       show what would happen; download and flash nothing
#
# Works on macOS and Linux. Everything it installs lives inside this folder (.tools/, .arduino/, build/).
set -eu

ROOT=$(cd "$(dirname "$0")" && pwd)
. "$ROOT/scripts/common.sh"

PORT=""; YES=0; DRY=0
while [ $# -gt 0 ]; do
  case "$1" in
    --port) [ $# -ge 2 ] || die "--port needs a value"; PORT="$2"; shift 2 ;;
    -y|--yes) YES=1; shift ;;
    --dry-run) DRY=1; shift ;;
    -h|--help) sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) die "unknown option: $1 (try --help)" ;;
  esac
done

say "Dad Notes installer"
say "-------------------"
say "This will: set up the ESP32 tools inside this folder, build the firmware, and flash it to a"
say "CrowPanel ESP32-S3 5.79\" e-paper connected by USB. The first run downloads the ESP32 toolchain, which needs about 6 GB of disk space."
if [ "$DRY" = 1 ]; then say "(dry run: nothing will be downloaded or flashed)"; fi
if [ "$YES" = 0 ] && [ "$DRY" = 0 ] && [ -t 0 ]; then
  printf 'Continue? [Y/n] '; read -r ans
  case "$ans" in n|N|no|NO) say "Cancelled."; exit 0 ;; esac
fi

# 1. arduino-cli ------------------------------------------------------------------------------------
say ""
say "1/5  Arduino command-line tool"
if command -v arduino-cli >/dev/null 2>&1; then
  say "     found: $(command -v arduino-cli)"
elif [ "$DRY" = 1 ]; then
  say "     not found: would install it into .tools/ using Arduino's official installer"
else
  command -v curl >/dev/null 2>&1 || die "curl is needed to download arduino-cli. Install curl, or install arduino-cli yourself: https://arduino.github.io/arduino-cli/"
  say "     not found: installing it into .tools/ (official installer from arduino.cc)"
  mkdir -p "$ROOT/.tools"
  tmp=$(mktemp)
  curl -fsSL -o "$tmp" https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh \
    || die "couldn't download the arduino-cli installer. See https://arduino.github.io/arduino-cli/ to install it manually, then run this again."
  BINDIR="$ROOT/.tools" sh "$tmp" >/dev/null 2>&1 || { rm -f "$tmp"; die "arduino-cli install failed. Install it manually (https://arduino.github.io/arduino-cli/) and run this again."; }
  rm -f "$tmp"
  command -v arduino-cli >/dev/null 2>&1 || die "arduino-cli still not found after install."
fi

# 2. toolchain + libraries --------------------------------------------------------------------------
say ""
say "2/5  ESP32 tools and display libraries (pinned versions)"
say "     $CORE"
printf '%s\n' "$LIBS" | sed 's/^/     /'
if [ "$DRY" = 0 ]; then
  arduino-cli core update-index >/dev/null 2>&1 || die "couldn't download the board index. Check your internet connection."
  arduino-cli core install "$CORE" >/dev/null 2>&1 || die "couldn't install $CORE. Run 'arduino-cli core install $CORE' to see why."
  printf '%s\n' "$LIBS" | while IFS= read -r lib; do
    arduino-cli lib install "$lib" >/dev/null 2>&1 || exit 1
  done || die "couldn't install a library. Run ./install.sh again, or check your connection."
  arduino-cli cache clean >/dev/null 2>&1 || true     # drop the downloaded archives (~1.7 GB), keep the installed tools
  say "     done"
fi

# 3. find the board ---------------------------------------------------------------------------------
say ""
say "3/5  Finding the panel on USB"
if [ "$DRY" = 1 ] && ! command -v arduino-cli >/dev/null 2>&1; then
  say "     (dry run: would look for a CH340 / CP210x / Espressif USB serial device)"
  PORT=${PORT:-"<auto-detected port>"}
elif [ -z "$PORT" ]; then
  ports=$(list_ports)
  count=$(printf '%s\n' "$ports" | grep -c . || true)
  if [ "$count" = 0 ]; then
    die "no ESP32 board found on USB.
  - Use a USB cable that carries data (some cables only charge).
  - Plug the panel straight into the computer, not through a hub.
  - If it still doesn't show up, install the CH340 USB driver (needed on some Macs and Windows PCs), or pass the port yourself: ./install.sh --port /dev/..."
  elif [ "$count" = 1 ]; then
    PORT="$ports"
  else
    [ "$YES" = 0 ] && [ -t 0 ] || die "several boards found; pick one with --port:
$ports"
    say "     several boards found:"
    i=1; printf '%s\n' "$ports" | while read -r p; do say "       $i) $p"; i=$((i + 1)); done
    printf '     which one? [1-%s] ' "$count"; read -r pick
    PORT=$(printf '%s\n' "$ports" | sed -n "${pick}p")
    [ -n "$PORT" ] || die "not a valid choice."
  fi
fi
say "     using $PORT"

# 4. secrets ----------------------------------------------------------------------------------------
say ""
say "4/5  Building the firmware"
if [ "$DRY" = 1 ]; then
  say "     would create a random OTA password (.ota_password) and build into build/"
else
  if [ ! -s "$ROOT/.ota_password" ]; then
    LC_ALL=C tr -dc 'a-z0-9' </dev/urandom | head -c 14 >"$ROOT/.ota_password"
    chmod 600 "$ROOT/.ota_password"
    say "     created a random OTA password (.ota_password)"
  else
    say "     reusing the existing OTA password (.ota_password)"
  fi
  printf '// Generated by install.sh. Do not commit.\n#define OTA_PASSWORD "%s"\n' "$(cat "$ROOT/.ota_password")" >"$ROOT/dad_notes/secrets.h"
  mkdir -p "$ROOT/build"
  say "     compiling (the first build takes a few minutes) ..."
  arduino-cli compile --fqbn "$FQBN" --build-path "$ROOT/build" "$ROOT/dad_notes" >"$ROOT/build/compile.log" 2>&1 \
    || { tail -n 25 "$ROOT/build/compile.log"; die "the build failed (full log: build/compile.log)."; }
  say "     built"
fi

# 5. flash ------------------------------------------------------------------------------------------
say ""
say "5/5  Flashing the panel"
if [ "$DRY" = 1 ]; then
  say "     would upload to $PORT at 230400 baud, falling back to 115200"
  say ""; say "Dry run finished."; exit 0
fi
ok=0
for speed in 230400 115200; do
  say "     uploading at $speed baud (about a minute) ..."
  if arduino-cli upload -p "$PORT" --fqbn "$FQBN,UploadSpeed=$speed" --input-dir "$ROOT/build" "$ROOT/dad_notes" >"$ROOT/build/upload.log" 2>&1; then
    ok=1; break
  fi
done
if [ "$ok" = 0 ]; then
  tail -n 12 "$ROOT/build/upload.log"
  die "the upload failed (full log: build/upload.log).
  Try: unplug the panel, hold its BOOT button, plug it in, release BOOT, then run ./install.sh again.
  Also check that nothing else (Arduino IDE, a serial monitor) is using $PORT."
fi

mac=$(sed -n 's/.*MAC: *\([0-9A-Fa-f:]\{17\}\).*/\1/p' "$ROOT/build/upload.log" | head -1)
if [ -n "$mac" ]; then
  host="dad-notes-$(printf '%s' "$mac" | awk -F: '{ print tolower($5 $6) }')"
  printf '%s\n' "$host" >"$ROOT/.panel_host"
else
  host="dad-notes-xxxx"
fi

cat <<EOF

Done. The panel is restarting with the new firmware.

Next steps:
  1. On your phone, join the Wi-Fi network   DadNotes-Setup
     (the screen shows these instructions; a setup page should pop up, or open 192.168.4.1)
  2. Pick your home Wi-Fi, enter its password, and paste the link to your Google Sheet.
     In the sheet: Share > General access > "Anyone with the link" (Viewer), then copy the link.
     Column A = date (2026-12-31 or 12/31/2026), column B = message. See README.md.

This panel's name on your network: $host
Update it later, without a cable, with:  ./ota.sh
EOF
