# Buttons, Dates, Modes and Language Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Show each note's date in a header, browse notes with the dial, refresh with its press, and choose the mode and language (English, Español, Both) on the setup page.

**Architecture:** Every good check saves the raw CSV to LittleFS. All selection, header text and sleep timing are pure functions in `notes_logic.h`, streaming over the CSV and unit-tested on the Mac. The sketch renders one "screen" (header + note) from that cache and redraws only when its hash or the status icon changes; a button wake browses the cache without Wi-Fi.

**Tech Stack:** Arduino (esp32 core 3.3.12, ESP32-S3), GxEPD2 1.6.9, U8g2_for_Adafruit_GFX 1.8.0, WiFiManager 2.0.17, LittleFS (part of the core), host tests with `g++ -std=c++17`.

**Spec:** `docs/superpowers/specs/2026-12-24-button-navigation-design.md`

## Global Constraints

- No new libraries, no version changes, no partition change (`default_8MB`: two app slots and the `spiffs` data partition LittleFS mounts).
- FQBN and pinned versions come from `scripts/common.sh`. Upload speed 230400.
- Buttons, active low: back (dial up) GPIO6, forward (dial down) GPIO4, press GPIO5, MENU GPIO2; EXIT GPIO1 unused. **Task 1 confirms these; if the panel disagrees, the panel wins.**
- Modes: `0` Date only, `1` Look back (default), `2` Look back and ahead. Languages: `0` English (default), `1` Español, `2` Both.
- The language changes only words the panel writes. Setup screens and setup pages stay English.
- Timing: check every 10 minutes; return to the current note 2 minutes after the last up/down press; stay awake 30 s after a button wake; MENU hold 3 s; settings page closes after 5 minutes.
- Source files are UTF-8; `«`, `»`, `·` and accented letters are written literally.
- Never commit `.ota_password` or `dad_notes/secrets.h`. Commit locally after each task; push only when the owner asks.
- Host tests: `sh tests/run.sh` must end with `ALL TESTS PASSED` and `PORT TESTS PASSED`.
- Build and flash (this Mac reuses the global Arduino install; run from the repo root):

```sh
export ARDUINO_DIRECTORIES_DATA="$HOME/Library/Arduino15" ARDUINO_DIRECTORIES_USER="$HOME/Documents/Arduino" ARDUINO_DIRECTORIES_DOWNLOADS="$HOME/Library/Arduino15/staging"
ROOT="$PWD"; . scripts/common.sh
arduino-cli compile --fqbn "$FQBN" --build-path build dad_notes
arduino-cli upload -p /dev/cu.usbserial-1120 --fqbn "$FQBN,UploadSpeed=230400" --input-dir build dad_notes
arduino-cli monitor -p /dev/cu.usbserial-1120 -c baudrate=115200
```

## Review Focus

1. A button is stuck or still held when the panel goes to sleep: it must not wake in a loop. (Task 5, `wakeMask` test)
2. The note on screen is removed from the sheet while browsing: show the next older note, or the current one. (Task 4, `screenFor` test)
3. Power was lost and no check has succeeded: no "Today", no arrows. (Task 4, `screenFor` test)
4. No saved notes yet (first boot after the update), or power lost mid-save: up/down do a check; a half-written file is never read. (Tasks 4 and 5)
5. A long or multi-line message with a header and a status icon: it stays between the rule and the icon, ending in `...` if it can't fit. (Task 4, on the panel)

---

### Task 1: Confirm the buttons on the real panel

**Files:**
- Create: `extras/button_test/button_test.ino`

**Interfaces:**
- Produces: the confirmed GPIO numbers for back, forward, press, MENU; whether the pins need internal pull-ups.

- [ ] **Step 1: Write the test sketch.** At boot, print the wake cause (and `esp_sleep_get_ext1_wakeup_status()` in hex) and the idle level of GPIO 1, 2, 4, 5, 6 with `pinMode(pin, INPUT)`. Then print `pressed GPIO<n>` on each falling edge (200 ms debounce). After 30 s without a press, print `sleeping` and deep sleep with `esp_sleep_enable_ext1_wakeup(mask of 2,4,5,6, ESP_EXT1_WAKEUP_ANY_LOW)` plus a 120 s timer.
- [ ] **Step 2: Build and flash it** (Global Constraints commands with `extras/button_test` and `--build-path build/button_test`). Expected: all five idle levels read `1`.
- [ ] **Step 3: Ask the owner to push, in this order:** dial up, dial down, dial press, MENU, EXIT. Expected GPIOs: 6, 4, 5, 2, 1.
- [ ] **Step 4: Check sleep.** Leave it alone for two minutes: only the timer may wake it. Then each button must wake it with its own bit set. If it wakes by itself or idle levels wander, add `rtc_gpio_pullup_en` for the four pins and `esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON)`, retest, and note it for Task 5.
- [ ] **Step 5: Put the current firmware back** (build and flash `dad_notes`). Expected: boot log shows `Dad Notes 1.7` and the note returns.
- [ ] **Step 6: Record any difference** in the Global Constraints above and in the spec's builder's notes, then commit: `git add extras/button_test docs && git commit -m "Button test sketch; pins confirmed on the panel"`.

---

### Task 2: Note selection and browsing steps

**Files:**
- Modify: `dad_notes/notes_logic.h`
- Test: `tests/test_logic.cpp`

**Interfaces:**
- Consumes: `eachRow`, `parseDate`, `trim`, `asciiFold`.
- Produces (namespace `dn`; dates are `yyyymmdd` ints, `0` means none):

```cpp
inline int dateKey(int y, int m, int d);
struct Note { int date = 0; std::string text; };
struct Window { Note prev, shown, next; };
// shown: newest note dated <= anchor. prev: newest dated < shown.date. next: oldest dated > anchor and <= limit.
inline Window findWindow(const std::string& csv, int anchor, int limit);
enum class Mode : uint8_t { DateOnly = 0, LookBack = 1, LookAhead = 2 };
inline int limitFor(Mode mode, int today);   // LookAhead: 99999999, else today
// pos: date of the note on screen, 0 = current. dir: -1 back, +1 forward. Returns the new pos.
inline int stepPosition(const std::string& csv, int today, Mode mode, int pos, int dir);
```

- [ ] **Step 1: Write the failing tests** (append inside `main`):

```cpp
  // --- findWindow / stepPosition ---
  const std::string cal = "date,message\n2026-12-28,f\n2026-12-20,a\n2026-12-22,b\n2026-12-23,c1\n2026-12-23,c2\n2026-12-25,e\n2026-12-26,\n";
  const int today = 20261224;
  using dn::Mode;
  CHECK(dn::dateKey(2026, 12, 4) == 20261204);
  auto wb = dn::findWindow(cal, today, dn::limitFor(Mode::LookBack, today));
  CHECK(wb.shown.date == 20261223 && wb.shown.text == "c2" && wb.prev.date == 20261222 && wb.next.date == 0);
  auto wa = dn::findWindow(cal, today, dn::limitFor(Mode::LookAhead, today));
  CHECK(wa.next.date == 20261225 && wa.next.text == "e");
  CHECK(dn::findWindow(cal, 20261221, today).shown.date == 20261220);       // position removed from the sheet
  CHECK(dn::findWindow("date,message\n", today, today).shown.date == 0);
  CHECK(dn::stepPosition(cal, today, Mode::LookBack, 0, -1) == 20261222);
  CHECK(dn::stepPosition(cal, today, Mode::LookBack, 20261222, -1) == 20261220);
  CHECK(dn::stepPosition(cal, today, Mode::LookBack, 20261220, -1) == 20261220);   // oldest: stays
  CHECK(dn::stepPosition(cal, today, Mode::LookBack, 20261222, +1) == 0);          // back on the current note
  CHECK(dn::stepPosition(cal, today, Mode::LookBack, 0, +1) == 0);                 // no future in Look back
  CHECK(dn::stepPosition(cal, today, Mode::LookAhead, 0, +1) == 20261225);
  CHECK(dn::stepPosition(cal, today, Mode::LookAhead, 20261225, +1) == 20261228);  // empty 12/26 skipped
  CHECK(dn::stepPosition(cal, today, Mode::LookAhead, 20261228, +1) == 20261228);
  CHECK(dn::stepPosition(cal, today, Mode::LookAhead, 20261225, -1) == 0);
  CHECK(dn::stepPosition(cal, today, Mode::DateOnly, 0, -1) == 0);
  CHECK(dn::stepPosition("2026-12-25,e\n", today, Mode::LookAhead, 0, +1) == 20261225);  // nothing yet, one coming
```

- [ ] **Step 2:** `sh tests/run.sh`. Expected: compile failure, `dateKey` is not a member of `dn`.
- [ ] **Step 3: Implement in `notes_logic.h`.** Rows with an empty folded message are ignored; on equal dates the later row wins. Use two `eachRow` passes at most and keep no per-row storage (a 200 KB sheet must not be copied). Include `<climits>` only if you use it.
- [ ] **Step 4:** `sh tests/run.sh`. Expected: both PASSED lines.
- [ ] **Step 5: Commit** `dad_notes/notes_logic.h tests/test_logic.cpp`: `"Logic: pick notes by date and step through them"`.

---

### Task 3: Header text in three languages

**Files:**
- Modify: `dad_notes/notes_logic.h`
- Test: `tests/test_logic.cpp`

**Interfaces:**
- Consumes: the `yyyymmdd` convention from Task 2.
- Produces:

```cpp
enum class Lang : uint8_t { English = 0, Spanish = 1, Both = 2 };
struct Header { std::string left, middle, right; };     // empty left/right = no arrow
inline int weekday(int date);                           // 0 = Sunday
// today 0 = clock unknown (no word, no arrows). shown/prev/next 0 = none.
inline Header headerFor(Lang lang, int today, int shown, int prev, int next);
inline std::string noNoteText(Lang lang);
```

Rules: the middle date is `shown`, or `today` when `shown` is 0. The word is Today when `shown` is 0 or equals `today`, Coming when later, none when earlier. Words and names are in the spec's Language table. In **Both**, an arrow is the day number only, plus `Mon/mon` when the neighbor's year or month differs from the middle date.

- [ ] **Step 1: Write the failing tests:**

```cpp
  // --- headerFor ---
  using dn::Lang;
  CHECK(dn::weekday(20261224) == 4 && dn::weekday(20261227) == 0 && dn::weekday(20280229) == 2);
  auto h = dn::headerFor(Lang::English, 20261224, 20261224, 20261223, 20261225);
  CHECK(h.left == "« Dec 23" && h.middle == "Today · Thu, Dec 24" && h.right == "Dec 25 »");
  h = dn::headerFor(Lang::Spanish, 20261224, 20261224, 20261223, 20261225);
  CHECK(h.left == "« 23 dic" && h.middle == "Hoy · jue 24 dic" && h.right == "25 dic »");
  h = dn::headerFor(Lang::Both, 20261224, 20261224, 20261223, 20261225);
  CHECK(h.left == "« 23" && h.middle == "Today / Hoy · Thu 24 Dec / jue 24 dic" && h.right == "25 »");
  h = dn::headerFor(Lang::Both, 20261224, 20261222, 20261130, 0);
  CHECK(h.left == "« 30 Nov/nov" && h.middle == "Tue 22 Dec / mar 22 dic" && h.right.empty());
  h = dn::headerFor(Lang::Both, 20261224, 20261230, 0, 20270102);
  CHECK(h.middle == "Coming / Próximo · Wed 30 Dec / mié 30 dic" && h.right == "2 Jan/ene »");
  CHECK(dn::headerFor(Lang::English, 20261224, 20261222, 0, 0).middle == "Tue, Dec 22");
  CHECK(dn::headerFor(Lang::Spanish, 20261224, 20261225, 0, 0).middle == "Próximo · vie 25 dic");
  CHECK(dn::headerFor(Lang::English, 20261224, 0, 0, 0).middle == "Today · Thu, Dec 24");
  h = dn::headerFor(Lang::English, 0, 20261222, 20261220, 20261223);
  CHECK(h.middle == "Tue, Dec 22" && h.left.empty() && h.right.empty());
  CHECK(dn::headerFor(Lang::English, 0, 0, 0, 0).middle.empty());
  CHECK(dn::noNoteText(Lang::English) == "No note yet");
  CHECK(dn::noNoteText(Lang::Spanish) == "Todavía no hay nota");
  CHECK(dn::noNoteText(Lang::Both) == "No note yet / Todavía no hay nota");
```

- [ ] **Step 2:** `sh tests/run.sh`. Expected: compile failure, `Lang` is not a member of `dn`.
- [ ] **Step 3: Implement.** `weekday` uses Sakamoto's method (no `<ctime>`).
- [ ] **Step 4:** `sh tests/run.sh`. Expected: both PASSED lines.
- [ ] **Step 5: Commit**: `"Logic: date header in English, Spanish or both"`.

---

### Task 4: Saved notes and the header on screen

**Files:**
- Create: `dad_notes/cache.h`
- Modify: `dad_notes/notes_logic.h`, `dad_notes/dad_notes.ino`
- Test: `tests/test_logic.cpp`

**Interfaces:**
- Consumes: `findWindow`, `limitFor`, `headerFor`, `noNoteText`, `Status` from `icons.h`.
- Produces:

```cpp
// notes_logic.h
struct Screen { Header header; std::string msg; int date = 0; };   // date of the note shown
inline Screen screenFor(const std::string& csv, Lang lang, Mode mode, int today, int pos);
inline uint32_t screenHash(const Screen& s);          // FNV-1a over left, middle, right, msg with a separator byte
// cache.h  (file /notes.csv)
bool cacheBegin();                                    // LittleFS.begin(true)
bool cacheLoad(std::string& csv);                     // false when absent
void cacheSave(const std::string& csv);               // only if changed; write /notes.tmp, then rename
void cacheClear();
// dad_notes.ino
dn::Mode gMode; dn::Lang gLang;                       // defaults LookBack, English; NVS keys "mode", "lang"
RTC_DATA_ATTR int gPos;                               // date being browsed, 0 = current
int todayKey();                                       // Eastern yyyymmdd; 0 when the year is < 2024
void render(Status status);
```

`screenFor`: anchor is `pos`, or `today` when `pos` is 0; a `pos` with no note at or before it falls back to `today`. No arrows in Date only.

`render`: builds the screen from the cache; redraws only when `screenHash` differs from NVS `"sig"` or the status differs from NVS `"icon"`; stores both, and stores `"ndate"` when `gPos` is 0. When `todayKey()` is 0, pass NVS `"ndate"` as `pos`. With no cache file, use NVS `"msg"` and `"date"` left by v1.7 (or `noNoteText`) and no arrows. `drawSetupScreen` sets `"sig"` to 0.

- [ ] **Step 1: Write the failing tests:**

```cpp
  // --- screenFor / screenHash ---
  auto s = dn::screenFor(cal, Lang::English, Mode::LookBack, today, 0);
  CHECK(s.msg == "c2" && s.date == 20261223 && s.header.middle == "Wed, Dec 23" && s.header.left == "« Dec 22" && s.header.right.empty());
  CHECK(dn::screenFor(cal, Lang::English, Mode::LookAhead, today, 0).header.right == "Dec 25 »");
  s = dn::screenFor(cal, Lang::English, Mode::DateOnly, today, 0);
  CHECK(s.header.left.empty() && s.header.right.empty());
  CHECK(dn::screenFor(cal, Lang::English, Mode::LookBack, today, 20261221).msg == "a");   // shown row deleted
  CHECK(dn::screenFor(cal, Lang::English, Mode::LookBack, today, 20261201).msg == "c2");  // nothing that old: current
  s = dn::screenFor(cal, Lang::English, Mode::LookBack, 0, 20261222);                      // clock unknown
  CHECK(s.msg == "b" && s.header.middle == "Tue, Dec 22" && s.header.left.empty() && s.header.right.empty());
  CHECK(dn::screenFor("", Lang::Spanish, Mode::LookBack, today, 0).msg == "Todavía no hay nota");
  auto before = dn::screenFor("2026-12-24,hi\n", Lang::English, Mode::LookBack, 20261224, 0);
  auto after = dn::screenFor("2026-12-24,hi\n", Lang::English, Mode::LookBack, 20261225, 0);
  CHECK(before.msg == after.msg && dn::screenHash(before) != dn::screenHash(after));      // midnight redraws
```

- [ ] **Step 2:** `sh tests/run.sh`, expect compile failure. Implement `screenFor` and `screenHash`; expect both PASSED lines.
- [ ] **Step 3: Remove `findTodayMessage`.** Rewrite the test helper `msgFor` on `findWindow(csv, key, key).shown`, counting it found only when `shown.date == key`. All earlier CSV tests must still pass.
- [ ] **Step 4: Write `cache.h`.** `cacheSave` compares with the old file in small chunks, never loading a second whole copy.
- [ ] **Step 5: Change the sketch.** `drawMessage` becomes `drawScreen(const dn::Screen&, Status)`: header in `u8g2_font_helvR18_tf` (drop to `helvR14` if the three parts plus 24 px exceed the width), baseline y=26, left at x=8, middle centred, right aligned to W-8; rule at y=36; note area from y=44 to the old bottom limit. `runCycle` keeps its checks, then `cacheSave(body)`, frees `body` (`std::string().swap(body)`, so a 200 KB sheet is never in memory twice) and `render(STATUS_OK)`; every failure path calls `render(...)` in place of `showStatus` (which is deleted, as is every use of the `"shown"` key). `setup()` calls `cacheBegin()` before the wipe test; `wipeIfBootHeld` also calls `cacheClear()`. `setenv("TZ", TZ_EASTERN, 1); tzset();` at the top of `setup()` so the date is right without a network sync. `connectOrConfigure`'s Wi-Fi failure path renders too.
- [ ] **Step 6: Build, flash, check on the panel.** This is also the upgrade from 1.7: no setup screen, Wi-Fi and link kept. The header reads `Today · <date>` (or the last note's date), with a `«` arrow if the sheet has an older row; the next wake logs no redraw. Put a ~500-character, two-line message for today in the sheet; once it shows, flash a throwaway build that treats Wi-Fi as failed: the text stays between the rule and the Wi-Fi icon. Flash the real build again.
- [ ] **Step 7: Commit**: `"Show the note's date; keep the sheet on the panel"`.

---

### Task 5: Dial browsing, refresh and timing

**Files:**
- Create: `dad_notes/buttons.h`
- Modify: `dad_notes/notes_logic.h`, `dad_notes/dad_notes.ino`
- Test: `tests/test_logic.cpp`

**Interfaces:**
- Consumes: `stepPosition`, `render`, `gPos`, `gMode`, `cacheLoad`, `todayKey`, Task 1's pins.
- Produces:

```cpp
// notes_logic.h
inline uint64_t wakeMask(Mode mode, uint64_t browseBits, uint64_t otherBits, uint64_t heldBits);
inline uint32_t sleepSeconds(int64_t now, int pos, int64_t returnAt, int64_t nextCheckAt);  // 1..600
// buttons.h
enum class Press : uint8_t { None, Back, Forward, Check, Settings };
void buttonsBegin();                    // INPUT + falling-edge interrupts into a small queue, 200 ms debounce
void buttonsFromWake(uint64_t ext1Bits);// queue the press that woke the board
Press nextPress();                      // Settings only if MENU stays low for 3 s; a shorter press is dropped
uint64_t browseBits(), otherBits(), heldBits();
// dad_notes.ino
RTC_DATA_ATTR int64_t gReturnAt, gNextCheckAt;
void serviceButtons();                  // apply queued presses; at most one redraw; sets gCheckWanted / gSettingsWanted
void doCheck();                         // gPos = 0, connect, runCycle, OTA window
```

- [ ] **Step 1: Write the failing tests:**

```cpp
  // --- wakeMask / sleepSeconds ---
  const uint64_t browse = (1ULL << 6) | (1ULL << 4), other = (1ULL << 5) | (1ULL << 2);
  CHECK(dn::wakeMask(Mode::LookBack, browse, other, 0) == (browse | other));
  CHECK(dn::wakeMask(Mode::DateOnly, browse, other, 0) == other);
  CHECK(dn::wakeMask(Mode::LookBack, browse, other, 1ULL << 5) == (browse | (1ULL << 2)));  // stuck press button
  CHECK(dn::sleepSeconds(1000, 0, 0, 1400) == 400);
  CHECK(dn::sleepSeconds(1000, 20261222, 1090, 1400) == 90);      // browsing: wake to return
  CHECK(dn::sleepSeconds(1000, 20261222, 900, 1400) == 1);        // overdue
  CHECK(dn::sleepSeconds(1000, 0, 0, 999999999) == 600);          // clock jumped
  CHECK(dn::sleepSeconds(1000, 0, 0, 0) == 1);
```

- [ ] **Step 2:** `sh tests/run.sh`, expect compile failure. Implement both; expect both PASSED lines.
- [ ] **Step 3: Write `buttons.h`**, using Task 1's pins and pull-up finding.
- [ ] **Step 4: `serviceButtons()`.** Back/Forward: ignored in Date only; if `todayKey()` is 0 or there is no cache, set `gCheckWanted`; else `gPos = stepPosition(...)` and `gReturnAt = now + 120`; after draining the queue call `render` once with the current NVS `"icon"` status. Check sets `gCheckWanted`, Settings sets `gSettingsWanted`. Call it from the Wi-Fi connect wait loop and the OTA loop (never while `otaBusy`); a wanted check or settings ends the OTA window early.
- [ ] **Step 5: `setup()` flow.** EXT1 wake: queue the wake press, no Wi-Fi, service buttons until 30 s pass with no press. BOOT wake and power-on: wipe test, then `doCheck()`. Timer wake: `doCheck()`. After any of these, keep running `doCheck()` while `gCheckWanted`.
- [ ] **Step 6: `sleepNow()`.** Set `gNextCheckAt = now + 600` only after a check. Wait up to 5 s for buttons to be released, then `esp_sleep_enable_ext1_wakeup(wakeMask(gMode, browseBits(), otherBits(), heldBits()), ESP_EXT1_WAKEUP_ANY_LOW)` (skip if the mask is 0), keep the BOOT `ext0` wake, and sleep `sleepSeconds(...)`.
- [ ] **Step 7: Build, flash, check on the panel,** reading the serial log:
  - From sleep, dial up shows the previous note in about 4 s with no Wi-Fi lines; several quick presses give one redraw.
  - Two minutes later it wakes, checks and shows the current note.
  - Dial press while browsing returns to today and checks. A press during a check is applied.
  - With browsing untouched, checks still come every 10 minutes.
  - `./ota.sh --no-build` still works after a timer wake.
- [ ] **Step 8: Commit**: `"Browse with the dial; press to check"`.

---

### Task 6: Mode and language on the setup page, MENU to change them

**Files:**
- Modify: `dad_notes/notes_logic.h`, `dad_notes/dad_notes.ino`
- Test: `tests/test_logic.cpp`

**Interfaces:**
- Consumes: `Mode`, `Lang`, `gSettingsWanted`, `cacheClear`, `doCheck`.
- Produces:

```cpp
inline std::string settingsHtml(Mode mode, Lang lang);               // two labelled <select>s named "mode" and "lang"
inline int parseChoice(const std::string& v, int fallback, int count); // digit in [0, count), else fallback
// dad_notes.ino
void openSettings();
```

Labels: "Buttons and date" with `Date only`, `Look back`, `Look back and ahead`; "Language / Idioma" with `English`, `Español`, `Both`.

- [ ] **Step 1: Write the failing tests:**

```cpp
  // --- settings ---
  std::string html = dn::settingsHtml(Mode::LookAhead, Lang::Both);
  CHECK(html.find("name='mode'") != std::string::npos && html.find("name='lang'") != std::string::npos);
  CHECK(html.find("<option value='2' selected>Look back and ahead</option>") != std::string::npos);
  CHECK(html.find("<option value='2' selected>Both</option>") != std::string::npos);
  CHECK(html.find("<option value='0'>Date only</option>") != std::string::npos);
  CHECK(dn::parseChoice("2", 1, 3) == 2 && dn::parseChoice("7", 1, 3) == 1 && dn::parseChoice("", 1, 3) == 1);
  CHECK(dn::parseChoice("x", 0, 3) == 0 && dn::parseChoice("-1", 1, 3) == 1);
```

- [ ] **Step 2:** `sh tests/run.sh`, expect compile failure. Implement both; expect both PASSED lines.
- [ ] **Step 3: First-time setup.** Load `gMode`/`gLang` at boot with `parseChoice`-style range checks. Add `WiFiManagerParameter(html.c_str())` after the link field (the string must outlive the portal) and `wm.setSaveParamsCallback` that reads `wm.server->arg("mode")` and `arg("lang")` through `parseChoice` and stores them.
- [ ] **Step 4: `openSettings()`.** Draw a "Change settings" screen: join `DadNotes-Setup`; open `192.168.4.1` and tap **Setup**; change the link, buttons or language, then **Save**; closes by itself after 5 minutes. Then, same fields prefilled: `setConfigPortalBlocking(false)`, `setParamsPage(true)`, menu `{"param"}`, `startConfigPortal(AP_NAME)`, call `process()` until saved or 5 minutes, `delay(1000)`, `stopConfigPortal()`. An empty link keeps the old one. A changed link calls `cacheClear()` and removes `"msg"`, `"date"`, `"ndate"`. Set `"sig"` to 0, `gPos` to 0, then `doCheck()` so the note comes back. Run it whenever `gSettingsWanted`, unless no Wi-Fi is saved (the first-time setup covers that).
- [ ] **Step 5: Build, flash, check on the panel:** hold MENU 3 s from sleep and while awake; the page shows the link and current choices; pick Both and save, and the note returns with the bilingual header without retyping the Wi-Fi password; a short MENU press does nothing; Date only makes up/down do nothing and removes arrows; Look back and ahead shows a future row as `Coming`; letting the page time out brings the note back.
- [ ] **Step 6: Commit**: `"Choose buttons and language on the setup page; hold MENU to change"`.

---

### Task 7: README, version and the full check

**Files:**
- Modify: `README.md`, `dad_notes/dad_notes.ino` (`FW_VERSION = "2.0"`), `docs/superpowers/specs/2026-12-24-button-navigation-design.md` (status line)

- [ ] **Step 1: README.** Add "Buttons" (dial up/down/press, hold MENU, BOOT) and "Language and modes" sections; add the two choices to the setup steps; say the panel now shows the date and saves the sheet; note that an unplugged panel keeps its last picture, header included, and that the settings page is an open network for up to 5 minutes and shows the sheet link; say "a little less with the date header" under How much text fits; add `cache.h`, `buttons.h` and `extras/button_test` to the repo table.
- [ ] **Step 2: Over-the-air update.** Run `./ota.sh` with the Global Constraints exports. Expected: boot log `2.0`; Wi-Fi, link, mode and language kept.
- [ ] **Step 3: Fresh setup.** Wipe with BOOT, run through setup choosing Both. Expected: bilingual header; `./install.sh --dry-run` still reads correctly.
- [ ] **Step 4: Failure criteria from the spec,** on the panel: no old or future note looks like today's (check across midnight or by editing dates); no future note in Date only or Look back; `sh tests/run.sh` passes and `git status` shows no secrets.
- [ ] **Step 5: Commit**: `"v2.0: dates, dial browsing, modes and language"`. Then ask the owner before pushing.
