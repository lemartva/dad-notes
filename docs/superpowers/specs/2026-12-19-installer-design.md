# Dad Notes installer — design (approved 2026-12-19)

## Intent
Share Dad Notes as a simple, cheap hobby project (blog post + repo). Someone with a CrowPanel ESP32-S3 5.79" (DIS08792E) clones the repo, runs one command, and has the firmware on their panel. No Arduino knowledge needed. Cost: one board, a USB cable, a free Google Sheet; no server, no subscription.

## Goals
- `./install.sh` takes a machine with nothing installed to a flashed panel.
- Repeatable: pinned tool and library versions; installer never touches the user's own Arduino setup.
- Safe by default: per-install random OTA password; unique per-board network name.
- Friendlier sheet setup: the portal accepts a normal Google Sheets "share" link and converts it to the CSV export link.
- README that doubles as the blog post skeleton.

## Non-goals / anti-goals
- No Windows installer in v1 (README gives manual Arduino IDE settings instead).
- No prebuilt binaries (they would share one OTA password).
- No support for other Elecrow panel sizes (pins and driver differ).
- Not a multi-panel manager; one checkout manages the panel it last installed.

## Approaches considered
1. **Build-from-source with a repo-local arduino-cli (chosen).** One source of truth, per-install secret, pinned versions. Cost: first run downloads ~the ESP32 core.
2. Prebuilt merged binary + esptool. Fast, but one shared OTA password and binaries in git.
3. PlatformIO project. Needs PlatformIO; less familiar to hobbyists.

## Behavior
`install.sh [--port PORT] [--yes]`:
1. Uses `arduino-cli` from PATH, else `.tools/arduino-cli` (official installer, into the repo).
2. All Arduino data in `.arduino/` inside the repo (env `ARDUINO_DIRECTORIES_DATA/USER/DOWNLOADS`).
3. Installs pinned: esp32:esp32@3.3.12, GxEPD2@1.6.9, U8g2_for_Adafruit_GFX@1.8.0, Adafruit GFX Library@1.12.6, Adafruit BusIO@1.17.4, WiFiManager@2.0.17.
4. Finds the board by USB ID (1a86:7523 CH340, 10c4 CP210x, 303a Espressif); menu if several; clear error if none.
5. Writes `.ota_password` (random, reused if present) and `dad_notes/secrets.h` (git-ignored).
6. Compiles with `esp32:esp32:esp32s3:FlashSize=8M,PartitionScheme=default_8MB`, uploads at 230400, falls back to 115200.
7. Reads the board MAC from the upload output, writes `.panel_host` = `dad-notes-<last 4 hex>`.
8. Prints next steps (join `DadNotes-Setup`, paste the sheet link).

`ota.sh` sources the same helpers, reads `.panel_host` and `.ota_password`.

Firmware: hostname `dad-notes-<mac4>`; OTA password from `secrets.h` (falls back to a documented default when building by hand); `normalizeSheetUrl()` in `notes_logic.h`.

## Left to the builder (my calls)
- Layout: `install.sh`, `ota.sh`, `scripts/common.sh`, `dad_notes/`, `extras/hello_dad/`, `examples/notes-example.csv`, `tests/`, `README.md`, `.gitignore`.
- Edge: if download of arduino-cli is needed and fails, print the manual URL and exit.
- The arduino-cli bootstrap download branch and a from-scratch run are only testable by downloading; run only with the user's okay.
