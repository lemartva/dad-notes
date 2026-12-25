// Hardware-free logic for Dad Notes: CSV parsing, date matching, text folding and word wrap.
// Header-only, standard C++ only, so it is unit-tested on the Mac (tests/run.sh) and used unchanged on the ESP32.
#pragma once
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace dn {

using Rows = std::vector<std::vector<std::string>>;
using Measure = std::function<int(const std::string&)>;   // pixel width of a UTF-8 string

inline std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) a++;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) b--;
  return s.substr(a, b - a);
}

// RFC 4180 CSV, streamed row by row so a big sheet never needs a second copy in memory.
// Handles quoted fields, "" escapes, commas/newlines inside quotes, CRLF or LF, leading UTF-8 BOM, blank lines.
// fn(const std::vector<std::string>& row) is called once per non-blank row.
template <class Fn>
inline void eachRow(const std::string& text, Fn&& fn) {
  std::vector<std::string> row;
  std::string field;
  bool inQuotes = false, fieldStarted = false;
  size_t i = 0;
  if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) i = 3;

  auto endField = [&]() { row.push_back(field); field.clear(); fieldStarted = false; };
  auto endRow = [&]() {
    if (fieldStarted || !field.empty() || !row.empty()) {
      endField();
      if (!(row.size() == 1 && row[0].empty())) fn(row);
    }
    row.clear();
  };

  for (; i < text.size(); i++) {
    char c = text[i];
    if (inQuotes) {
      if (c == '"') {
        if (i + 1 < text.size() && text[i + 1] == '"') { field += '"'; i++; }
        else inQuotes = false;
      } else field += c;
    } else if (c == '"') { inQuotes = true; fieldStarted = true; }
    else if (c == ',') { endField(); fieldStarted = true; }
    else if (c == '\r') { /* ignore; the \n ends the row */ }
    else if (c == '\n') endRow();
    else { field += c; fieldStarted = true; }
  }
  endRow();
}

inline Rows parseCsv(const std::string& text) {
  Rows rows;
  eachRow(text, [&](const std::vector<std::string>& r) { rows.push_back(r); });
  return rows;
}

inline bool isLeap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
inline int daysIn(int y, int m) {
  static const int dm[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return (m == 2 && isLeap(y)) ? 29 : dm[m - 1];
}

// Accepts YYYY-MM-DD, M/D/YYYY, M/D/YY (surrounding spaces ok). Rejects anything else.
inline bool parseDate(const std::string& raw, int& y, int& m, int& d) {
  std::string s = trim(raw);
  if (s.empty()) return false;
  std::vector<std::string> parts;
  char sep = s.find('-') != std::string::npos ? '-' : (s.find('/') != std::string::npos ? '/' : 0);
  if (!sep) return false;
  std::string cur;
  for (char c : s) { if (c == sep) { parts.push_back(cur); cur.clear(); } else cur += c; }
  parts.push_back(cur);
  if (parts.size() != 3) return false;
  for (auto& p : parts) {
    if (p.empty() || p.size() > 4) return false;
    for (char c : p) if (c < '0' || c > '9') return false;
  }
  int a = std::stoi(parts[0]), b = std::stoi(parts[1]), c = std::stoi(parts[2]);
  int yy, mm, dd;
  if (sep == '-') {
    if (parts[0].size() != 4) return false;
    yy = a; mm = b; dd = c;
  } else {
    mm = a; dd = b; yy = c;
    if (parts[2].size() == 2) yy += 2000;
    else if (parts[2].size() != 4) return false;
  }
  if (yy < 2000 || mm < 1 || mm > 12 || dd < 1 || dd > daysIn(yy, mm)) return false;
  y = yy; m = mm; d = dd;
  return true;
}

// Fold curly punctuation to ASCII; keep Latin-1 letters (the U8g2 *_tf fonts cover them); anything else -> '?'.
inline std::string asciiFold(const std::string& in) {
  std::string out;
  size_t i = 0;
  while (i < in.size()) {
    unsigned char c = in[i];
    uint32_t cp; int len;
    if (c < 0x80) { cp = c; len = 1; }
    else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; len = 2; }
    else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; len = 3; }
    else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; len = 4; }
    else { out += '?'; i++; continue; }
    if (i + len > in.size()) { out += '?'; break; }
    bool bad = false;
    for (int k = 1; k < len; k++) {
      unsigned char cc = in[i + k];
      if ((cc & 0xC0) != 0x80) { bad = true; break; }
      cp = (cp << 6) | (cc & 0x3F);
    }
    if (bad) { out += '?'; i++; continue; }
    size_t start = i; i += len;

    switch (cp) {
      case 0x2018: case 0x2019: case 0x201A: case 0x201B: out += '\''; continue;
      case 0x201C: case 0x201D: case 0x201E: case 0x201F: out += '"'; continue;
      case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015: out += '-'; continue;
      case 0x2022: out += '*'; continue;
      case 0x2026: out += "..."; continue;
      case 0x00A0: case 0x2009: case 0x200A: case 0x202F: out += ' '; continue;
      case 0x200B: case 0x200C: case 0x200D: case 0xFEFF: continue;   // zero-width
      case '\t': out += ' '; continue;
      case '\r': continue;
    }
    if (cp < 0x20 && cp != '\n') continue;       // other control chars
    if (cp < 0x80 || (cp >= 0xA0 && cp <= 0xFF)) out.append(in, start, len);
    else out += '?';
  }
  return out;
}

inline bool looksLikeHtml(const std::string& body) {
  size_t i = 0;
  if (body.size() >= 3 && (unsigned char)body[0] == 0xEF && (unsigned char)body[1] == 0xBB && (unsigned char)body[2] == 0xBF) i = 3;
  while (i < body.size() && (body[i] == ' ' || body[i] == '\t' || body[i] == '\r' || body[i] == '\n')) i++;
  return i < body.size() && body[i] == '<';
}

// ---------- picking notes by date ----------
// Dates are yyyymmdd ints so they compare and store easily; 0 means "none".
inline int dateKey(int y, int m, int d) { return y * 10000 + m * 100 + d; }

struct Note { int date = 0; std::string text; };
struct Window { Note prev, shown, next; };

// Calls fn(date, message) for every row that has both a readable date and a non-empty message.
template <class Fn>
inline void eachNote(const std::string& csv, Fn&& fn) {
  eachRow(csv, [&](const std::vector<std::string>& row) {
    int y, m, d;
    if (row.size() < 2 || !parseDate(row[0], y, m, d)) return;
    std::string msg = trim(asciiFold(row[1]));
    if (!msg.empty()) fn(dateKey(y, m, d), msg);
  });
}

// shown: newest note dated <= anchor. prev: newest dated before shown. next: oldest dated after anchor, up to limit.
// Streams the CSV twice and keeps three notes, however big the sheet is. On equal dates the later row wins.
inline Window findWindow(const std::string& csv, int anchor, int limit) {
  Window w;
  eachNote(csv, [&](int date, const std::string& msg) {
    if (date <= anchor) {
      if (date >= w.shown.date) w.shown = {date, msg};
    } else if (date <= limit && (!w.next.date || date <= w.next.date)) {
      w.next = {date, msg};
    }
  });
  eachNote(csv, [&](int date, const std::string& msg) {
    if (date < w.shown.date && date >= w.prev.date) w.prev = {date, msg};
  });
  return w;
}

enum class Mode : uint8_t { DateOnly = 0, LookBack = 1, LookAhead = 2 };
inline int limitFor(Mode mode, int today) { return mode == Mode::LookAhead ? 99999999 : today; }

// One press of the dial. pos is the date of the note on screen (0 = the current one), dir is -1 back or +1 forward.
// Returns the new pos; at either end it stays where it is.
inline int stepPosition(const std::string& csv, int today, Mode mode, int pos, int dir) {
  if (mode == Mode::DateOnly) return 0;
  const int limit = limitFor(mode, today);
  const Window here = findWindow(csv, pos ? pos : today, limit);
  const int target = dir < 0 ? here.prev.date : here.next.date;
  if (!target) return pos;
  return target == findWindow(csv, today, limit).shown.date ? 0 : target;
}

// ---------- the date header, in English, Spanish or both ----------
enum class Lang : uint8_t { English = 0, Spanish = 1, Both = 2 };
struct Header { std::string left, middle, right; };     // an empty left/right means no arrow

// 0 = Sunday (Sakamoto's method).
inline int weekday(int date) {
  static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  int y = date / 10000;
  const int m = date / 100 % 100, d = date % 100;
  if (m < 3) y--;
  return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

inline const char* dayName(int date, bool es) {
  static const char* en[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  static const char* sp[] = {"dom", "lun", "mar", "mié", "jue", "vie", "sáb"};
  return (es ? sp : en)[weekday(date)];
}
inline const char* monthName(int date, bool es) {
  static const char* en[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  static const char* sp[] = {"ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sep", "oct", "nov", "dic"};
  return (es ? sp : en)[date / 100 % 100 - 1];
}

// An arrow's date. In Both, the day alone unless the neighbour is in another month, so a bare number can't mislead.
inline std::string arrowDate(Lang lang, int date, int reference) {
  const std::string day = std::to_string(date % 100);
  if (lang == Lang::English) return std::string(monthName(date, false)) + " " + day;
  if (lang == Lang::Spanish) return day + " " + monthName(date, true);
  if (date / 100 == reference / 100) return day;
  return day + " " + monthName(date, false) + "/" + monthName(date, true);
}

// today 0 = clock unknown: no "Today"/"Coming" and no arrows. shown/prev/next 0 = none.
inline Header headerFor(Lang lang, int today, int shown, int prev, int next) {
  Header h;
  const int date = shown ? shown : today;
  if (!date) return h;

  const std::string day = std::to_string(date % 100);
  const std::string en = std::string(dayName(date, false)) + ", " + monthName(date, false) + " " + day;
  const std::string es = std::string(dayName(date, true)) + " " + day + " " + monthName(date, true);
  const std::string both = std::string(dayName(date, false)) + " " + day + " " + monthName(date, false) + " / " + es;
  h.middle = lang == Lang::English ? en : lang == Lang::Spanish ? es : both;
  if (!today) return h;

  if (date >= today) {
    const bool coming = date > today;
    const std::string wordEn = coming ? "Coming" : "Today", wordEs = coming ? "Próximo" : "Hoy";
    const std::string word = lang == Lang::English ? wordEn : lang == Lang::Spanish ? wordEs : wordEn + " / " + wordEs;
    h.middle = word + " · " + h.middle;
  }
  if (prev) h.left = "« " + arrowDate(lang, prev, date);
  if (next) h.right = arrowDate(lang, next, date) + " »";
  return h;
}

inline std::string noNoteText(Lang lang) {
  if (lang == Lang::Spanish) return "Todavía no hay nota";
  if (lang == Lang::Both) return "No note yet / Todavía no hay nota";
  return "No note yet";
}

// ---------- what the panel shows ----------
struct Screen { Header header; std::string msg; int date = 0; };   // date of the note shown, 0 = none

// pos: the note being browsed, 0 = the current one. today 0 = clock unknown.
inline Screen screenFor(const std::string& csv, Lang lang, Mode mode, int today, int pos) {
  const int limit = limitFor(mode, today);
  Window w = findWindow(csv, pos ? pos : today, limit);
  if (pos && !w.shown.date) w = findWindow(csv, today, limit);   // nothing that old any more
  const bool arrows = mode != Mode::DateOnly;
  Screen s;
  s.date = w.shown.date;
  s.msg = w.shown.date ? w.shown.text : noNoteText(lang);
  s.header = headerFor(lang, today, w.shown.date, arrows ? w.prev.date : 0, arrows ? w.next.date : 0);
  return s;
}

// FNV-1a over everything visible, so the panel redraws only when something changed.
inline uint32_t screenHash(const Screen& s) {
  uint32_t h = 2166136261u;
  for (const std::string* part : {&s.header.left, &s.header.middle, &s.header.right, &s.msg}) {
    for (unsigned char c : *part) h = (h ^ c) * 16777619u;
    h = (h ^ 0xFFu) * 16777619u;     // 0xFF never appears in UTF-8: keeps the parts apart
  }
  return h;
}

// ---------- sleeping and waking ----------
// Which buttons may wake the panel. A button still held low is left out, or it would wake the board in a loop.
inline uint64_t wakeMask(Mode mode, uint64_t browseBits, uint64_t otherBits, uint64_t heldBits) {
  const uint64_t bits = mode == Mode::DateOnly ? otherBits : (browseBits | otherBits);
  return bits & ~heldBits;
}

// Seconds to sleep: to the return time while browsing, else to the next check. Never more than the 10 minutes
// between checks (the clock can jump when it syncs), never zero.
inline uint32_t sleepSeconds(int64_t now, int pos, int64_t returnAt, int64_t nextCheckAt) {
  const int64_t left = (pos ? returnAt : nextCheckAt) - now;
  if (left < 1) return 1;
  return left > 600 ? 600u : (uint32_t)left;
}

// ---------- setup page choices ----------
inline std::string selectHtml(const char* name, const char* label, const char* const* options, int count, int chosen) {
  std::string h = std::string("<br/><label for='") + name + "'>" + label + "</label><br/><select id='" + name +
                  "' name='" + name + "'>";
  for (int i = 0; i < count; i++)
    h += "<option value='" + std::to_string(i) + "'" + (i == chosen ? " selected" : "") + ">" + options[i] + "</option>";
  return h + "</select><br/>";
}

inline std::string settingsHtml(Mode mode, Lang lang) {
  static const char* modes[] = {"Date only", "Look back", "Look back and ahead"};
  static const char* langs[] = {"English", "Español", "Both"};
  return selectHtml("mode", "Buttons and date", modes, 3, (int)mode) +
         selectHtml("lang", "Language / Idioma", langs, 3, (int)lang);
}

// A posted or stored choice: one digit in [0, count), anything else keeps the fallback.
inline int parseChoice(const std::string& v, int fallback, int count) {
  if (v.size() != 1 || v[0] < '0' || v[0] >= '0' + count) return fallback;
  return v[0] - '0';
}

// The setup page keeps a pointer to its form, so the form is rewritten in place when the choices change.
constexpr size_t SETTINGS_HTML_SIZE = 768;
inline bool writeSettingsHtml(char* out, size_t size, Mode mode, Lang lang) {
  const std::string html = settingsHtml(mode, lang);
  if (html.size() >= size) return false;
  std::memcpy(out, html.c_str(), html.size() + 1);
  return true;
}

// result is what HTTPClient::writeToStream returned: negative means the transfer was cut off partway.
inline bool downloadComplete(int result, size_t got) { return result >= 0 && got > 0; }

// True if any row starts with a date we can read. A sheet with none is set up wrong (or isn't the right sheet).
inline bool hasAnyDate(const std::string& csv) {
  bool any = false;
  eachRow(csv, [&](const std::vector<std::string>& row) {
    int y, m, d;
    if (!row.empty() && parseDate(row[0], y, m, d)) any = true;
  });
  return any;
}

// Length in bytes of the UTF-8 character starting at s[i].
inline size_t charLen(const std::string& s, size_t i) {
  size_t n = 1;
  while (i + n < s.size() && ((unsigned char)s[i + n] & 0xC0) == 0x80) n++;
  return n;
}

// Greedy word wrap. Explicit '\n' starts a new line. Words wider than maxWidth are split by character.
inline std::vector<std::string> wrapText(const std::string& s, int maxWidth, const Measure& measure) {
  std::vector<std::string> lines;
  std::vector<std::string> paragraphs;
  std::string p;
  for (char c : s) { if (c == '\n') { paragraphs.push_back(p); p.clear(); } else p += c; }
  paragraphs.push_back(p);

  for (const auto& para : paragraphs) {
    std::vector<std::string> words;
    std::string w;
    for (char c : para) { if (c == ' ') { if (!w.empty()) words.push_back(w); w.clear(); } else w += c; }
    if (!w.empty()) words.push_back(w);

    std::string cur;
    for (const auto& word : words) {
      if (!cur.empty()) {
        std::string trial = cur + " " + word;
        if (measure(trial) <= maxWidth) { cur = trial; continue; }
        lines.push_back(cur); cur.clear();
      }
      if (measure(word) <= maxWidth) { cur = word; continue; }
      // word too wide for a line: split by character
      std::string chunk;
      for (size_t i = 0; i < word.size();) {
        size_t n = charLen(word, i);
        std::string ch = word.substr(i, n);
        if (!chunk.empty() && measure(chunk + ch) > maxWidth) { lines.push_back(chunk); chunk.clear(); }
        chunk += ch; i += n;
      }
      cur = chunk;
    }
    lines.push_back(cur);   // may be "" for a blank paragraph
  }
  while (!lines.empty() && lines.back().empty()) lines.pop_back();
  return lines;
}

// Shorten a line and add "..." so it fits maxWidth.
inline std::string ellipsize(const std::string& line, int maxWidth, const Measure& measure) {
  std::string base = line;
  while (!base.empty()) {
    std::string t = base + "...";
    if (measure(t) <= maxWidth) return t;
    size_t i = base.size() - 1;
    while (i > 0 && ((unsigned char)base[i] & 0xC0) == 0x80) i--;
    base.erase(i);
  }
  return "...";
}

// Turns a normal Google Sheets share/edit link into the CSV export link of that tab (gid, default 0).
// Export links, published-to-web links (/d/e/... or /pub) and non-Google URLs are returned unchanged (trimmed).
inline std::string normalizeSheetUrl(const std::string& raw) {
  std::string url = trim(raw);
  const std::string prefix = "https://docs.google.com/spreadsheets/d/";
  if (url.compare(0, prefix.size(), prefix) != 0) return url;
  size_t idEnd = url.find_first_of("/?#", prefix.size());
  std::string id = url.substr(prefix.size(), idEnd == std::string::npos ? std::string::npos : idEnd - prefix.size());
  if (id.empty() || id == "e") return url;
  std::string rest = idEnd == std::string::npos ? "" : url.substr(idEnd);
  if (rest.compare(0, 7, "/export") == 0 || rest.compare(0, 4, "/pub") == 0) return url;
  std::string gid = "0";
  size_t g = url.find("gid=");
  if (g != std::string::npos) {
    size_t e = g + 4;
    while (e < url.size() && url[e] >= '0' && url[e] <= '9') e++;
    if (e > g + 4) gid = url.substr(g + 4, e - (g + 4));
  }
  return prefix + id + "/export?format=csv&gid=" + gid;
}

}  // namespace dn
