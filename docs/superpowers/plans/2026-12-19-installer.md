# Dad Notes Installer Implementation Plan

> **For agentic workers:** Use superpowers:executing-plans. Not a git repo yet, so no commit steps.

**Goal:** `./install.sh` takes a clean macOS/Linux machine to a flashed CrowPanel, with a safe per-install OTA password.

**Architecture:** Shell scripts share `scripts/common.sh` (repo-local arduino-cli data dirs, pinned versions, FQBN). The sketch reads an optional git-ignored `dad_notes/secrets.h`. URL normalizing lives in `notes_logic.h` with host tests.

**Tech Stack:** POSIX sh, arduino-cli, esp32 core 3.3.12, python3 (JSON parsing only).

**Spec:** `docs/superpowers/specs/2026-12-19-installer-design.md`

## Global Constraints
- Pinned: esp32:esp32@3.3.12, GxEPD2@1.6.9, U8g2_for_Adafruit_GFX@1.8.0, Adafruit GFX Library@1.12.6, Adafruit BusIO@1.17.4, WiFiManager@2.0.17.
- FQBN `esp32:esp32:esp32s3:FlashSize=8M,PartitionScheme=default_8MB`; upload speed 230400, fallback 115200.
- USB IDs accepted: 1a86:7523, 10c4:ea60, 303a:*. Hostname `dad-notes-<last 4 hex of MAC>`. AP name stays `DadNotes-Setup`.
- Installer must never write outside the repo except installing arduino-cli into `.tools/`.
- Secrets (`.ota_password`, `.panel_host`, `dad_notes/secrets.h`, `.arduino/`, `.tools/`, `build/`) are git-ignored.

## Review Focus
1. User pastes the Sheets `/edit?usp=sharing` link, one with `#gid=N`, or an already-correct export or published link: each must work; correct ones untouched.
2. Several serial devices (Bluetooth, hubs) or none: installer must pick only known USB IDs, menu for >1, readable error for 0.
3. Re-running the installer: reuse the existing OTA password and not re-download anything.
4. Upload fails at 230400: retry at 115200, then explain how to enter flash mode (hold BOOT while plugging in).
5. Paths with spaces in the repo location.

### Task 1: normalizeSheetUrl (host tests)
**Files:** Modify `dad_notes/notes_logic.h`, `tests/test_logic.cpp`.
**Interface (Produces):** `std::string dn::normalizeSheetUrl(const std::string& url)` — trims; for `https://docs.google.com/spreadsheets/d/<id>/...` (id not `e`) returns `https://docs.google.com/spreadsheets/d/<id>/export?format=csv&gid=<N>` with N from `gid=N` in the URL, else 0; leaves export links, published `/d/e/...` links and non-Google URLs unchanged (trimmed).
- [ ] Tests first: edit link with `?usp=sharing` -> gid 0; `/edit#gid=123` -> gid 123; `/edit?gid=7#gid=7`; already `export?format=csv&gid=5` unchanged; `/d/e/2PACX-abc/pub?output=csv` unchanged; `https://example.com/a.csv` unchanged; surrounding spaces trimmed; empty -> empty.
- [ ] Run `sh tests/run.sh`, expect failure; implement; expect `ALL TESTS PASSED`.

### Task 2: Firmware changes
**Files:** Modify `dad_notes/dad_notes.ino`; Create `dad_notes/secrets.h.example`.
- [ ] `#if __has_include("secrets.h") #include "secrets.h" #else #define OTA_PASSWORD "dadnotes" #endif`; hostname = `dad-notes-` + last two MAC bytes (`esp_read_mac(.., ESP_MAC_WIFI_STA)`), used for `WiFi.setHostname` and `ArduinoOTA.setHostname`, printed at boot.
- [ ] Apply `dn::normalizeSheetUrl` when saving the portal field and when reading the stored URL.
- [ ] Bump `FW_VERSION` to "1.4"; compile (expect no errors).

### Task 3: scripts/common.sh and install.sh
**Files:** Create `scripts/common.sh`, `install.sh`.
**Interfaces:** `common.sh` exports `ROOT`, `FQBN`, `ARDUINO_DIRECTORIES_*`, `PATH` (with `.tools`), functions `say`, `die`, `find_cli`.
- [ ] `install.sh` steps per spec (cli → pinned installs → port → secrets → compile → upload with fallback → `.panel_host` from `MAC:` line → next steps). Flags `--port`, `--yes`, `--dry-run` (prints what it would do, no downloads or flashing).
- [ ] Verify: `sh -n`, `./install.sh --dry-run` output reads correctly; port detection function tested with fake JSON.

### Task 4: ota.sh
- [ ] Source `scripts/common.sh`; read `.panel_host` (fallback `dad-notes.local`) and `.ota_password` (fallback `dadnotes`); keep rest. `sh -n` passes.

### Task 5: Repo files
- [ ] Move `hello_dad` to `extras/hello_dad`; add `examples/notes-example.csv`, `.gitignore`, `README.md` (what/cost, steps, sheet setup, updating, message length table, power notes, troubleshooting, manual Arduino IDE settings).

### Task 6: Real-board verification
- [ ] Run `./install.sh` against the connected board using repo-local dirs (this downloads the ESP32 core, so only after the user agrees). Then: boot log shows v1.4 and `dad-notes-xxxx`, `./ota.sh` updates it.
