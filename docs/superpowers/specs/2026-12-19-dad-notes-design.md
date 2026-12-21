# Dad Notes — design (approved 2026-12-19)

## Intent
A wall-mounted e-paper panel (Elecrow CrowPanel ESP32-S3 5.79", 792x272 B/W) shows one big note per day for Dad. The notes live in a Google Sheet (date, message columns) that is published as CSV. After first setup nobody needs a laptop.

## Goals
- Show today's message, large, centered, auto-sized to fit.
- If there is no row for today (or Wi-Fi/download fails), keep showing the last note.
- Survive power loss: last note + its date persisted in NVS.
- Wi-Fi setup via WiFiManager captive portal; the CSV URL is a portal field saved on the device.
- OTA updates.

## Non-goals / anti-goals
- No clutter on screen, no flicker: redraw only when the message text changes.
- No blocking forever on Wi-Fi failure (drains battery); portal times out.
- No touch/buttons UI beyond "hold BOOT at power-up to wipe settings".

## Constraints
- Hardware: pins CLK12 MOSI11 CS45 DC46 RST47 BUSY48, panel power GPIO7 (HIGH). GxEPD2 `GxEPD2_579_GDEY0579T93`, U8g2_for_Adafruit_GFX fonts.
- Flash with `esp32:esp32:esp32s3:FlashSize=8M,PartitionScheme=default_8MB,UploadSpeed=230400` (921600 fails on this CH340). 8 MB scheme has two app slots, so OTA works.
- Time: NTP, US Eastern (`EST5EDT,M3.2.0,M11.1.0`).

## Approaches considered
1. **Deep sleep, 60 s OTA window after each wake (chosen).** Works on battery or USB; e-paper holds the image.
2. Always awake + light sleep, OTA any time. Only sensible on a wall adapter; more power.
3. Deep sleep + device pulls firmware from a URL. Needs hosting; more moving parts.

## Behavior
- First boot / no Wi-Fi saved: screen shows "Connect to Wi-Fi DadNotes-Setup"; portal has a CSV URL field. BOOT held at power-up wipes Wi-Fi and URL.
- Each wake (every 30 min, timer deep sleep): join Wi-Fi, NTP sync, download CSV (HTTPS, follow redirects), parse, pick today's row, redraw if message differs from stored one, stay awake ~60 s for ArduinoOTA, deep sleep.
- CSV: skip header; quoted fields with commas/newlines/escaped quotes; dates accepted as `YYYY-MM-DD`, `M/D/YYYY`, `M/D/YY`; if a date repeats, the last row wins.
- Layout: word-wrap into the screen minus a margin; pick the largest font from a descending list that fits; center horizontally and vertically.

## Left to the builder (my calls)
- One sketch `dad_notes/dad_notes.ino`; Hello Dad test stays in `hello_dad/`.
- Wi-Fi retry: if connect fails on a normal wake, keep the last note and sleep; portal only when no credentials exist.
- OTA hostname `dad-notes`.
- HTTPS validated with the ESP32 core's built-in CA bundle; fall back to insecure only if that proves impossible, and say so.
