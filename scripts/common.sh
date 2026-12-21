# Shared setup for install.sh and ota.sh. Source it after setting ROOT; do not run it.
#   ROOT=$(cd "$(dirname "$0")" && pwd); . "$ROOT/scripts/common.sh"

# Board settings: ESP32-S3, 8 MB flash, two app slots (needed for OTA).
FQBN="esp32:esp32:esp32s3:FlashSize=8M,PartitionScheme=default_8MB"

# Pinned versions, so a library update can't change how the display behaves.
CORE="esp32:esp32@3.3.12"
LIBS='GxEPD2@1.6.9
U8g2_for_Adafruit_GFX@1.8.0
Adafruit GFX Library@1.12.6
Adafruit BusIO@1.17.4
WiFiManager@2.0.17'

# Keep everything inside the repo so we never touch the user's own Arduino setup.
# (Advanced: set these three variables yourself before running to reuse an existing Arduino install.)
export ARDUINO_DIRECTORIES_DATA="${ARDUINO_DIRECTORIES_DATA:-$ROOT/.arduino/data}"
export ARDUINO_DIRECTORIES_USER="${ARDUINO_DIRECTORIES_USER:-$ROOT/.arduino/user}"
export ARDUINO_DIRECTORIES_DOWNLOADS="${ARDUINO_DIRECTORIES_DOWNLOADS:-$ROOT/.arduino/downloads}"
export ARDUINO_BOARD_MANAGER_ADDITIONAL_URLS="https://espressif.github.io/arduino-esp32/package_esp32_index.json"
export PATH="$ROOT/.tools:$PATH"

say() { printf '%s\n' "$*"; }
die() { printf '\nError: %s\n' "$*" >&2; exit 1; }

# Reads `arduino-cli board list --format json` on stdin; prints the address of each serial port whose USB
# vendor ID is a known ESP32 board chip: 1a86 (CH340), 10c4 (CP210x), 303a (Espressif native USB).
ports_from_json() {
  tr '{},' '\n\n\n' |
    sed -n 's/.*"address": *"\([^"]*\)".*/A \1/p; s/.*"vid": *"0[xX]\([0-9A-Fa-f]*\)".*/V \1/p' |
    awk '/^A / { addr = substr($0, 3) }
         /^V / { v = tolower(substr($0, 3)); if (v == "1a86" || v == "10c4" || v == "303a") print addr }'
}

list_ports() { arduino-cli board list --format json 2>/dev/null | ports_from_json; }
