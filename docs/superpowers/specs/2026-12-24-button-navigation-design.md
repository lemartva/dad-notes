# Dad Notes: dates, buttons, modes and language — design

Status: built in v2.0. Approved 2026-12-25, built on v1.7. Plan: `../plans/2026-12-25-button-navigation.md`.

## Intent

- Refresh on demand with the dial's center press.
- Look through other days' notes with the dial's up and down.
- Show each note's date, so an old note is never mistaken for today's.
- Let the owner choose how much of this is on, from the setup page.
- Serve a bilingual family: English, Spanish or both.

## Modes

| Mode | Header | Dial up / down | Dial press |
|---|---|---|---|
| Date only | date, no arrows | nothing | check the sheet now |
| Look back (default) | date and arrows | notes up to today | back to today and check |
| Look back and ahead | date and arrows | past and future notes | back to today and check |

## Screen

792 x 272. A header line with a thin rule under it, then the note as now (largest font that fits).

```
| « Dec 23              Today · Thu, Dec 24              Dec 25 » |
| --------------------------------------------------------------- |
|                  Recuerde comerse las arepas.                   |
|                                                                 |
| [status icon, only when a check failed]                         |
```

- Middle of the header: `Today · Thu, Dec 24` for today, `Coming · Fri, Dec 25` for a future note, `Tue, Dec 22` for a past one.
- `« Dec 23` / `Dec 25 »` name the neighboring notes and appear only when there is one the mode allows.
- The sketch above is English; the words follow the language choice (below).
- `« » ·` are used because the fonts cover Latin-1 only.

## Language

A setup page choice, "Language / Idioma": **English** (default, my call), **Español** or **Both**. It changes only the words the panel writes. Notes are shown as typed, in either language.

```
English   « Dec 23          Today · Thu, Dec 24          Dec 25 »
Español   « 23 dic           Hoy · jue 24 dic            25 dic »
Both      « 23    Today / Hoy · Thu 24 Dec / jue 24 dic    25 »
```

| English | Español |
|---|---|
| Today | Hoy |
| Coming | Próximo |
| No note yet | Todavía no hay nota |
| Sun Mon Tue Wed Thu Fri Sat | dom lun mar mié jue vie sáb |
| Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec | ene feb mar abr may jun jul ago sep oct nov dic |

- **Both** shows the two at once, English first, split by ` / `. The sheet needs no extra column (chosen).
- In **Both**, an arrow shows only the day number. When that neighbor is in another month it adds the month, as in `« 30 Nov/nov` (my call, so a bare number can't mislead).
- The first-time setup screen and setup page stay in English.

## Behavior

- **Which note is "current":** the newest note dated today or earlier. A day with no row keeps the previous note, shown with its own date. A sheet with nothing up to today shows "No note yet" in the chosen language.
- **Up / down:** step one note, skipping days without one. At either end, nothing happens.
- **Return:** 2 minutes after the last up/down press, the panel does a normal check and shows the current note.
- **Presses during work:** a press while the panel is downloading or redrawing is not lost. Several quick presses lead to one redraw, at the final position.
- **Offline:** up/down never need Wi-Fi.
- **Redraws:** only when what would be shown changes (note, header, arrows or icon). At midnight the header changes once.
- **Speed:** expect about 4 seconds from a sleeping panel to the new screen (estimate: the log shows about 3.3 s of refresh). Partial refresh is out of scope unless this feels too slow.
- **Clock unknown** (power was lost and no check has succeeded since): up/down do a check instead of browsing, because "today" can't be known and future notes must not show.
- **Unchanged:** 10-minute checks, the 60 s OTA window after a check, status icons, BOOT (tap: check; hold 3 s: wipe).
- **Added after the first try on the panel:** a check someone asked for shows a "checking" icon in the status-icon corner (partial update, no flash), and ends with a full redraw. Timed checks show nothing.

## Settings

- The setup page gets a choice, "Buttons and date": Date only / Look back / Look back and ahead. Default: Look back. It also gets the "Language / Idioma" choice. Panels upgraded by OTA get both defaults.
- **Hold MENU 3 s** (asleep or awake) reopens the setup page with the sheet link, mode and language filled in. Changing them does not require retyping the Wi-Fi password and erases nothing. Saving closes the page; after 5 minutes with no save it closes by itself. Either way the note comes back.
- The BOOT wipe also deletes the saved notes, the mode and the language.

## Approaches

**Where browsing gets its notes**
- *Save all dated notes on the panel at each check (chosen, my call).* Browsing is offline and quick. Costs a small file system and code to keep it current.
- *Download on each press.* Less code, but each press waits for Wi-Fi and fails without it.

**Changing the mode later**
- *MENU hold reopens setup (chosen; proposed by me, not objected to).*
- *Setup only.* Simpler, but every change means a wipe and retyping everything.

**What "mixed" means**
- *Both languages in every header (chosen).* Nothing extra to type; a busier header.
- *Each day follows its note, through a third sheet column.* Cleaner, but the column has to be filled in.

## How (builder's notes)

- Buttons, from Elecrow's `5.79_key` example, **not yet checked on this panel**: up GPIO6, down GPIO4, press GPIO5, MENU GPIO2, EXIT GPIO1 (unused). Active low.
- Wake from deep sleep on those pins with `ext1` (any low); keep `ext0` for BOOT. In Date only mode, up/down are not wake sources.
- A button wake does not start Wi-Fi. It stays awake 30 s for more presses, then sleeps until the 2-minute return.
- Notes go in a LittleFS file in the existing data partition (partition scheme unchanged, so OTA still works). Write only when the content changes.
- Header font: `helvR18` or smaller. From the font data, a long **Both** header with two other-month arrows just fits the 792 px width in `helvR18` (about 9 px to spare each side); `helvB18` overlaps.
- Parsing, note selection, neighbor lookup and header text go in `notes_logic.h` with host tests. Duplicate dates keep today's rule: the last non-empty row wins.

## Not doing

Partial refresh, the EXIT button, languages besides English and Spanish, translating notes, searching notes, more than one note per day.

## Would make this a failure

- An old or future note that looks like today's.
- A future note visible in Date only or Look back.
- Battery or OTA behavior getting worse when nobody touches the buttons.

## Build order

1. Print button presses on the real panel to confirm the pins and dial directions.
2. Note collection, selection and header text (all three languages), test first.
3. Header and layout on screen.
4. Button wake, browsing and the 2-minute return.
5. Mode and language on the setup page, then the MENU hold.
6. README and a full check on the panel.
