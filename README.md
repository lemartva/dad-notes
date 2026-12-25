<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/logo-dark.svg">
    <img src="assets/logo.svg" width="360" alt="Dad Notes">
  </picture>
</p>

# Dad Notes

A small e-paper screen that shows **one big message a day**, taken from a Google Sheet you edit from anywhere.
Type "Dinner at 6, bring the good bread" into a spreadsheet, and a few minutes later it's on the wall.
Each note shows its date, the dial flips through other days, and the panel can speak English, Spanish or both.

- **Cheap:** one board, one USB cable, a free Google Sheet. No server, no subscription, no app.
- **Simple:** one install command, then a 2-minute setup from your phone.
- **Gentle on power:** the screen holds its picture with no power; the board sleeps between checks.

## What you need

- An **Elecrow CrowPanel ESP32-S3 5.79" e-paper display (DIS08792E)**, 792×272, black and white. About $32 on one reseller when I checked; look at Elecrow for the current price.
- A USB data cable (some cables only charge) and a computer running **macOS or Linux**. (Windows: see [Manual install](#manual-install-arduino-ide).)
- A Google account for the sheet.
- About **6 GB** of free disk space: the ESP32 toolchain the installer downloads is big (it covers every ESP32 chip), and the first run takes a while.

This is built for that exact panel. Other Elecrow sizes use different pins and display drivers, so they won't work without changes.

## Quick start

```bash
git clone https://github.com/lemartva/dad-notes.git
cd dad-notes
./install.sh
```

Plug the panel into your computer first. The installer sets everything up inside this folder (it won't touch any Arduino setup you already have), builds the firmware, and flashes the panel. The first run is slow because it downloads the ESP32 toolchain.

Then, on your phone:

1. Join the Wi-Fi network **DadNotes-Setup** (the screen tells you this).
2. A setup page opens. If it doesn't, go to `192.168.4.1`.
3. Pick your home Wi-Fi, type its password, and paste your Google Sheet link.
4. Optionally change **Buttons and date** and **Language / Idioma** (see below), then save.

That's it. The panel joins your Wi-Fi, reads the sheet, and shows today's message under today's date.

## The sheet

Make a Google Sheet with the **date in column A** and the **message in column B**. A header row is fine.

| A (date)   | B (message)                       |
|------------|-----------------------------------|
| 2027-01-01 | Happy New Year!                   |
| 2027-01-02 | Call me this weekend.             |
| 2027-01-03 | Dinner at 6, bring the good bread.|

(There's a ready-made file in [`examples/notes-example.csv`](examples/notes-example.csv): import it into a new sheet.)

- Dates can be `2027-01-01` or `1/1/2027` (a 2-digit year works too).
- Share the sheet so **"Anyone with the link" can view**, then paste its normal share link into the setup page. The panel converts it to the CSV address itself.
- The panel checks the **US Eastern** date. If today has no row, it shows the **newest earlier message, with its own date**.
- Editing a row? The new text appears at the next check (every 10 minutes). Pressing the dial (or BOOT) makes it check right away.

## Buttons

| Button | What it does |
|---|---|
| Dial up | The previous day's note |
| Dial down | The next note |
| Press the dial | Back to the current note, and check the sheet now |
| Hold MENU for 3 seconds | Change the sheet link, buttons or language |
| BOOT | Tap: wake and check. Hold 3 s while asleep: wipe everything (see **Start over**) |

Browsing uses the copy of the sheet saved on the panel, so it works without Wi-Fi. A press that wakes the panel takes a few seconds to show. Two minutes after the last up/down press, the panel checks the sheet and goes back to the current note.

## Language and modes

Choose both on the setup page. To change them later, hold MENU for 3 seconds, join **DadNotes-Setup**, open `192.168.4.1` and tap **Setup**. You don't retype the Wi-Fi password. The page closes by itself after 5 minutes.

| Buttons and date | What you get |
|---|---|
| Date only | The date above the note. Dial up/down do nothing. |
| Look back (default) | Date and arrows. Notes up to today. |
| Look back and ahead | Also future notes, marked **Coming**. |

**Language / Idioma** changes the words the panel writes: the day and month names, "Today" and "Coming". Your notes appear as you typed them, in any mix of the two languages.

| Language | The header looks like |
|---|---|
| English (default) | `« Dec 23    Today · Thu, Dec 24    Dec 25 »` |
| Español | `« 23 dic    Hoy · jue 24 dic    25 dic »` |
| Both | `« 23    Today / Hoy · Thu 24 Dec / jue 24 dic    25 »` |

`«` and `»` appear only when there is an older or newer note to show.

## How much text fits

The panel picks the largest text that fits your whole message, and wraps at word boundaries. Rough guide, with the date header above the note:

| Message length | Text size | Lines |
|---|---|---|
| up to ~40 characters | very large | 2 |
| up to ~120 | large | 4 |
| up to ~250 | medium | 6 |
| up to ~400 | small | 7 |

A longer message ends in `...`. While a status icon is showing, a little less fits (about 350 characters at the most).

Accented letters work (é, ñ). Emoji and symbols outside the font show up as `?`. Curly quotes and dashes are converted to plain ones.

## Updating the firmware

Wirelessly, from a computer on the same Wi-Fi as the panel:

```bash
./ota.sh
```

It builds, waits for the panel to wake (it only listens for about a minute after each check), and uploads. Press the dial or BOOT briefly on the panel to wake it sooner. **Don't hold BOOT for 3 seconds**: that wipes the Wi-Fi settings and the sheet link.

## Power

- **USB charger:** works indefinitely.
- **USB power bank:** many banks switch themselves off when the load is tiny, and this panel sleeps at tiny loads, so it may stop after the first boot. Use a bank with an "always-on" or low-current mode, or a wall charger.
- **LiPo battery:** the board has a battery connector. Check the polarity markings on the board against your battery before plugging it in; reversed polarity can destroy the board. Battery life depends on the check interval (`SLEEP_MINUTES` in `dad_notes/dad_notes.ino`) and the 60-second OTA window it opens after each check. I haven't measured it.

If the panel loses power, the screen keeps its last picture, header included, so it can still say "Today" on a later day. The date next to it is the note's real date.

## Status icons

When you ask for a check (press the dial, tap BOOT, or save the settings), two arrows in a circle show in the bottom-left corner while it runs. The screen then redraws, even if nothing changed. The 10-minute checks are silent.

If a check fails, the panel keeps using its saved copy of the sheet and shows a small icon in the bottom-left corner. It goes away at the next good check.

| Icon | What it means | What to check |
|---|---|---|
| Crossed-out Wi-Fi | It couldn't join your network after 3 tries | Router, password, distance |
| Bug | Wi-Fi works, but something else failed: the clock sync, the sheet download, or the sheet itself | Sheet sharing and link; dates in column 1 like `2026-12-24` |

For the exact reason, connect the panel by USB and read the serial log (115200 baud). A crash or a dead battery shows no icon.

## Troubleshooting

- **"no ESP32 board found":** try another USB cable (data, not charge-only), plug straight into the computer, or install the CH340 USB driver. You can also pass the port: `./install.sh --port /dev/cu.usbserial-XXXX`.
- **Upload fails:** unplug the panel, hold its BOOT button, plug it in, release BOOT, run `./install.sh` again.
- **Screen says "Let's get connected":** no Wi-Fi or sheet link is saved yet (or they were wiped). Join `DadNotes-Setup` and enter them.
- **Wi-Fi password changed, or the panel moved to another network:** it can't connect, so it keeps showing the last message and retries. Wipe the settings (see **Start over** below) and redo the setup.
- **Nothing changes after editing the sheet:** the date in column A must be today or earlier (the newest one wins); the share setting must be "Anyone with the link"; the message cell must not be empty.
- **Start over:** wait until the panel is asleep (about a minute after it last updated the screen), then press and hold BOOT for 5 seconds. It wakes, sees the button still held after 3 seconds, and wipes the Wi-Fi, sheet link, saved sheet and choices; the screen then says "Let's get connected". A press while the panel is awake does nothing.

## Manual install (Arduino IDE)

If you can't use `install.sh` (for example on Windows):

- Board: **ESP32S3 Dev Module** (esp32 core **3.3.12**), Flash Size **8MB**, Partition Scheme **"8M with spiffs (3MB APP/1.5MB SPIFFS)"**, PSRAM **Disabled**, Upload Speed **230400**.
- Libraries: GxEPD2 1.6.9, U8g2_for_Adafruit_GFX 1.8.0, Adafruit GFX Library 1.12.6, Adafruit BusIO 1.17.4, WiFiManager 2.0.17.
- Open `dad_notes/dad_notes.ino`. Optionally copy `dad_notes/secrets.h.example` to `dad_notes/secrets.h` and set your own OTA password (without it the default `dadnotes` is used, which anyone on your Wi-Fi could guess).

## How it works

Every 10 minutes the board wakes, joins Wi-Fi, gets the time from NTP (US Eastern), downloads the sheet as CSV, saves it, picks the newest note up to today, and redraws only if something visible changed. It then stays awake for about a minute for OTA updates and goes back to deep sleep. The saved sheet and your settings are stored on the board, so a power cut doesn't lose them.

## What's in the repo

| Path | What it is |
|---|---|
| `install.sh` | one-command installer |
| `ota.sh` | wireless update |
| `dad_notes/` | the firmware: `dad_notes.ino`, `notes_logic.h` (CSV, dates, header, wrapping), `cache.h` (saved sheet), `buttons.h` (dial and MENU) |
| `extras/hello_dad/` | tiny sketch that just shows "Hello Dad": a quick check that the screen works |
| `extras/button_test/` | prints each button press on the serial monitor, to check the pins on your panel |
| `tests/` | `sh tests/run.sh` runs the logic tests on your computer (needs `g++`) |
| `docs/` | design notes |
| `LICENSE` | MIT license |

## Security note

The installer makes a random OTA password and keeps it in `.ota_password` (never committed). Anyone on your Wi-Fi who knew it could replace the panel's firmware, so keep that file private.

The setup network **DadNotes-Setup** has no password. While it is up, anyone nearby can join it. After holding MENU (up to 5 minutes) they can see or change your sheet link, buttons and language; the Wi-Fi, firmware upload and erase pages are blocked there. During the first setup, or after a wipe, the setup library also offers firmware upload without a password, so finish the setup and don't leave it waiting.

## License

MIT. Fork it, extend it, repurpose it, sell it. The one condition: keep the copyright notice and the `LICENSE` text with the code, and please mention this project (Dad Notes) when you share your version. See [LICENSE](LICENSE).

The libraries keep their own licenses. The installer downloads them onto your computer; they are not part of this repo. **GxEPD2 (the display driver) is GPL-3.0**, so if you share a compiled firmware file, that file contains GxEPD2 and you must also offer its source under the GPL-3.0 terms. Building and flashing it for your own panel carries no such obligation. This is a general note, not legal advice.
