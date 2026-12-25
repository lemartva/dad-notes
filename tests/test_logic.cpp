#include <cstdio>
#include <string>
#include <vector>
#include <functional>
#include "../dad_notes/notes_logic.h"

static int fails = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); fails++; } } while (0)

static std::string msgFor(const std::string& csv, int y, int m, int d, bool* found = nullptr) {
  const int key = dn::dateKey(y, m, d);
  const dn::Note note = dn::findWindow(csv, key, key).shown;
  const bool f = note.date == key;
  if (found) *found = f;
  return f ? note.text : std::string();
}

int main() {
  // --- parseDate ---
  int y, m, d;
  CHECK(dn::parseDate("2026-12-19", y, m, d) && y == 2026 && m == 12 && d == 19);
  CHECK(dn::parseDate("12/19/2026", y, m, d) && y == 2026 && m == 12 && d == 19);
  CHECK(dn::parseDate("12/19/26", y, m, d) && y == 2026 && m == 12 && d == 19);
  CHECK(dn::parseDate("1/5/2027", y, m, d) && y == 2027 && m == 1 && d == 5);
  CHECK(dn::parseDate("  2026-12-19  ", y, m, d) && d == 19);
  CHECK(!dn::parseDate("2026-13-40", y, m, d));
  CHECK(!dn::parseDate("date", y, m, d));
  CHECK(!dn::parseDate("", y, m, d));
  CHECK(!dn::parseDate("2026-02-30", y, m, d));

  // --- parseCsv ---
  auto rows = dn::parseCsv("a,b\r\n\"Hi, Dad \"\"the man\"\"\",x\n\"line1\nline2\",y\n");
  CHECK(rows.size() == 3);
  CHECK(rows[1][0] == "Hi, Dad \"the man\"");
  CHECK(rows[2][0] == "line1\nline2");
  CHECK(rows[2][1] == "y");

  // --- the note for one date ---
  bool f;
  CHECK(msgFor("date,message\n2026-12-19,Hello Dad\n", 2026, 12, 19, &f) == "Hello Dad" && f);
  CHECK(msgFor("date,message\n12/19/2026,Slash dates\n", 2026, 12, 19, &f) == "Slash dates" && f);
  msgFor("date,message\n2026-12-18,Yesterday\n", 2026, 12, 19, &f);
  CHECK(!f);                                                  // no entry for today
  // Review 1: BOM + CRLF
  CHECK(msgFor("\xEF\xBB\xBF" "date,message\r\n2026-12-19,With BOM\r\n", 2026, 12, 19, &f) == "With BOM" && f);
  // Review 3: empty message
  msgFor("date,message\n2026-12-19,\n", 2026, 12, 19, &f);
  CHECK(!f);
  msgFor("date,message\n2026-12-19,   \n", 2026, 12, 19, &f);
  CHECK(!f);
  // duplicate date: last wins
  CHECK(msgFor("d,m\n2026-12-19,first\n2026-12-19,second\n", 2026, 12, 19, &f) == "second");
  // header is skipped because "date" doesn't parse as a date; a sheet with no header still works
  CHECK(msgFor("2026-12-19,No header row\n", 2026, 12, 19, &f) == "No header row" && f);
  // Review 2: curly punctuation folds to ASCII; Latin-1 letters kept; others become ?
  CHECK(msgFor("d,m\n2026-12-19,\"It\xE2\x80\x99s \xE2\x80\x9Cgreat\xE2\x80\x9D \xE2\x80\x94 caf\xC3\xA9\xE2\x80\xA6\"\n", 2026, 12, 19, &f)
        == "It's \"great\" - caf\xC3\xA9...");
  CHECK(dn::asciiFold("\xF0\x9F\x98\x80 hi") == "? hi");     // emoji -> ?
  CHECK(dn::asciiFold("a\xC2\xA0" "b") == "a b");             // nbsp

  // --- looksLikeHtml (Review 5) ---
  CHECK(dn::looksLikeHtml("<!DOCTYPE html><html>"));
  CHECK(dn::looksLikeHtml("  \n<html lang=en>"));
  CHECK(!dn::looksLikeHtml("date,message\n"));
  CHECK(!dn::looksLikeHtml(""));

  // --- wrapText (Review 4) --- measure: 10 px per UTF-8 character
  auto measure = [](const std::string& s) { int n = 0; for (unsigned char c : s) if ((c & 0xC0) != 0x80) n++; return n * 10; };
  auto w1 = dn::wrapText("aaaa bbbb cc", 50, measure);
  CHECK(w1.size() == 3 && w1[0] == "aaaa" && w1[1] == "bbbb" && w1[2] == "cc");
  auto w2 = dn::wrapText("aaaa bb cc", 60, measure);
  CHECK(w2.size() == 2 && w2[0] == "aaaa" && w2[1] == "bb cc");
  auto w3 = dn::wrapText("abcdefghijkl", 50, measure);        // 12-char word, 5 per line
  CHECK(w3.size() == 3 && w3[0] == "abcde" && w3[1] == "fghij" && w3[2] == "kl");
  auto w4 = dn::wrapText("one\ntwo", 500, measure);           // explicit newline
  CHECK(w4.size() == 2 && w4[0] == "one" && w4[1] == "two");
  auto w5 = dn::wrapText("caf\xC3\xA9 caf\xC3\xA9", 40, measure); // UTF-8 never split mid-character
  CHECK(w5.size() == 2 && w5[0] == "caf\xC3\xA9");
  CHECK(dn::wrapText("", 100, measure).empty());
  CHECK(dn::ellipsize("abcdefghij", 60, measure) == "abc...");
  CHECK(dn::ellipsize("abc", 100, measure) == "abc...");   // caller only uses it on lines that don't fit

  // --- normalizeSheetUrl (Review 1) ---
  const std::string base = "https://docs.google.com/spreadsheets/d/ABC123_-xyz/";
  CHECK(dn::normalizeSheetUrl(base + "edit?usp=sharing") == base + "export?format=csv&gid=0");
  CHECK(dn::normalizeSheetUrl(base + "edit#gid=123") == base + "export?format=csv&gid=123");
  CHECK(dn::normalizeSheetUrl(base + "edit?gid=7#gid=7") == base + "export?format=csv&gid=7");
  CHECK(dn::normalizeSheetUrl(base + "export?format=csv&gid=5") == base + "export?format=csv&gid=5");
  CHECK(dn::normalizeSheetUrl("https://docs.google.com/spreadsheets/d/e/2PACX-abc/pub?output=csv") ==
        "https://docs.google.com/spreadsheets/d/e/2PACX-abc/pub?output=csv");
  CHECK(dn::normalizeSheetUrl("https://example.com/a.csv") == "https://example.com/a.csv");
  CHECK(dn::normalizeSheetUrl("  " + base + "edit  ") == base + "export?format=csv&gid=0");
  CHECK(dn::normalizeSheetUrl("").empty());

  // --- hasAnyDate: a sheet with no readable date at all is a setup mistake (bug icon) ---
  CHECK(dn::hasAnyDate("date,message\n2026-12-24,hi\n"));
  CHECK(dn::hasAnyDate("12/1/2026,old note\n"));
  CHECK(!dn::hasAnyDate("date,message\nDec 24,hi\n"));
  CHECK(!dn::hasAnyDate("date,message\n"));
  CHECK(!dn::hasAnyDate(""));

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

  // --- settings ---
  std::string html = dn::settingsHtml(Mode::LookAhead, Lang::Both);
  CHECK(html.find("name='mode'") != std::string::npos && html.find("name='lang'") != std::string::npos);
  CHECK(html.find("<option value='2' selected>Look back and ahead</option>") != std::string::npos);
  CHECK(html.find("<option value='2' selected>Both</option>") != std::string::npos);
  CHECK(html.find("<option value='0'>Date only</option>") != std::string::npos);
  CHECK(dn::parseChoice("2", 1, 3) == 2 && dn::parseChoice("7", 1, 3) == 1 && dn::parseChoice("", 1, 3) == 1);
  CHECK(dn::parseChoice("x", 0, 3) == 0 && dn::parseChoice("-1", 1, 3) == 1);

  // --- a download cut off partway must not replace the saved sheet ---
  CHECK(dn::downloadComplete(120, 120));
  CHECK(!dn::downloadComplete(-11, 40));     // read timeout after 40 bytes
  CHECK(!dn::downloadComplete(-5, 40));      // connection lost
  CHECK(!dn::downloadComplete(0, 0));        // empty

  // --- the setup form is rewritten in place after each save ---
  char form[dn::SETTINGS_HTML_SIZE];
  for (int mo = 0; mo < 3; mo++)
    for (int la = 0; la < 3; la++) {
      CHECK(dn::writeSettingsHtml(form, sizeof form, (Mode)mo, (Lang)la));
      CHECK(std::string(form) == dn::settingsHtml((Mode)mo, (Lang)la));
    }
  CHECK(!dn::writeSettingsHtml(form, 10, Mode::LookBack, Lang::Both));

  if (fails == 0) printf("ALL TESTS PASSED\n");
  return fails ? 1 : 0;
}
