// Dad Notes — shows today's message from a published Google Sheet (CSV) on the
// Elecrow CrowPanel ESP32-S3 5.79" e-paper (792x272, B/W).
//
// Every 10 min: wake -> Wi-Fi -> NTP (US Eastern) -> download CSV -> save it -> show the newest note up to today
// with its date -> redraw only if something visible changed -> stay awake 60 s for OTA -> deep sleep.
// Any failure => the last saved sheet stays in use, with a small icon.
// The dial wakes the panel and browses the saved sheet without Wi-Fi; its press checks right away and shows a
// "checking" icon meanwhile.
// Holding MENU for 3 s reopens the setup page (sheet link, buttons, language).
//
// Design: docs/superpowers/specs/2026-12-19-dad-notes-design.md and 2026-12-24-button-navigation-design.md
// Pure logic (CSV, dates, header, wrapping): notes_logic.h (unit-tested on the Mac with tests/run.sh).

#include <WiFi.h>
#include <WiFiManager.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoOTA.h>
#include <Preferences.h>
#include <SPI.h>
#include <GxEPD2_BW.h>
#include <U8g2_for_Adafruit_GFX.h>
#include <esp_sleep.h>
#include <esp_sntp.h>
#include <esp_mac.h>
#include <driver/gpio.h>
#include <time.h>
#include "notes_logic.h"
#include "logo.h"
#include "icons.h"
#include "cache.h"
#include "buttons.h"
#include "busy.h"

// OTA password: ./install.sh writes a random one to secrets.h (git-ignored). Building by hand without it
// falls back to a well-known default, so change it (see secrets.h.example) if the panel is on a shared network.
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef OTA_PASSWORD
#define OTA_PASSWORD "dadnotes"
#endif

// ---------- settings ----------
constexpr const char *FW_VERSION = "2.0";                   // shown in the boot log; bump on each release
constexpr uint32_t SLEEP_MINUTES = 10;                      // wake every 10 minutes
constexpr uint32_t RETURN_SECONDS = 120;                    // browsing returns to the current note after this
constexpr uint32_t BROWSE_AWAKE_MS = 30000;                 // stay up after a button wake, for more presses
constexpr uint32_t SETTINGS_TIMEOUT_MS = 5UL * 60 * 1000;   // the settings page closes by itself
constexpr uint32_t OTA_WINDOW_MS = 60000;                   // stay awake for OTA after each cycle
constexpr int WIFI_RETRIES = 2;                             // extra tries before keeping the last note
constexpr const char *AP_NAME = "DadNotes-Setup";           // Wi-Fi setup portal name
constexpr const char *TZ_EASTERN = "EST5EDT,M3.2.0,M11.1.0";
constexpr size_t MAX_CSV_BYTES = 200 * 1024;
constexpr int BOOT_BUTTON_PIN = 0;                                 // hold ~3 s while awake to wipe Wi-Fi + sheet link

// ---------- CrowPanel 5.79" e-paper pins ----------
constexpr int EPD_POWER = 7;   // panel power rail switch, HIGH = on
constexpr int EPD_SCK = 12;
constexpr int EPD_MOSI = 11;
constexpr int EPD_CS = 45;
constexpr int EPD_DC = 46;
constexpr int EPD_RST = 47;
constexpr int EPD_BUSY = 48;

GxEPD2_BW<GxEPD2_579_GDEY0579T93, GxEPD2_579_GDEY0579T93::HEIGHT> display(
    GxEPD2_579_GDEY0579T93(EPD_CS, EPD_DC, EPD_RST, EPD_BUSY));
U8G2_FOR_ADAFRUIT_GFX u8g2;
Preferences prefs;               // namespace "dadnotes": url, mode, lang, sig (hash of the screen), icon (Status on screen), ndate
                                 // msg and date were written by v1.7 and are only read, until the first sheet is saved
dn::Mode gMode = dn::Mode::LookBack;
dn::Lang gLang = dn::Lang::English;
char gChoicesHtml[dn::SETTINGS_HTML_SIZE];                 // the setup form points at this
RTC_DATA_ATTR int gPos = 0;      // date of the note being browsed (yyyymmdd), 0 = the current one
RTC_DATA_ATTR int64_t gReturnAt = 0, gNextCheckAt = 0;     // clock seconds: end of browsing, next check
bool gChecked = false;           // a check ran during this wake
bool gCheckWanted = false, gSettingsWanted = false;        // asked for by a button
String otaHost;                  // dad-notes-<last 4 hex of MAC>, set in setup()
bool displayReady = false;
volatile bool otaBusy = false;

// Largest first. All are the full-character (_tf) variants.
static const uint8_t *const FONTS[] = {
  u8g2_font_logisoso58_tf, u8g2_font_logisoso50_tf, u8g2_font_logisoso46_tf, u8g2_font_logisoso42_tf,
  u8g2_font_logisoso38_tf, u8g2_font_logisoso34_tf, u8g2_font_logisoso30_tf, u8g2_font_logisoso28_tf,
  u8g2_font_logisoso24_tf, u8g2_font_logisoso20_tf,
};
constexpr size_t NFONTS = sizeof(FONTS) / sizeof(FONTS[0]);

// ---------- display ----------
// keepImage: the next drawing only updates part of the screen, so the driver must not clear it first.
void ensureDisplay(bool keepImage = false) {
  if (displayReady) return;
  digitalWrite(EPD_POWER, HIGH);
  delay(50);
  SPI.begin(EPD_SCK, -1, EPD_MOSI, EPD_CS);
  display.epd2.selectSPI(SPI, SPISettings(4000000, MSBFIRST, SPI_MODE0));
  display.init(115200, !keepImage, 2, false);
  display.setRotation(0);   // 792 wide x 272 tall
  u8g2.begin(display);
  u8g2.setFontMode(1);
  u8g2.setForegroundColor(GxEPD_BLACK);
  u8g2.setBackgroundColor(GxEPD_WHITE);
  displayReady = true;
}

int measureUtf8(const std::string &s) { return u8g2.getUTF8Width(s.c_str()); }

constexpr int HEADER_BASELINE = 26, RULE_Y = 36, NOTE_TOP = 50;   // room under the rule for accents (É, Ú)

// The date header and its rule, then the note in the largest font that fits, centred. At the smallest size,
// truncate with "...".
void drawScreen(const dn::Screen &screen, Status status) {
  ensureDisplay();
  const std::string &msg = screen.msg;
  const dn::Header &head = screen.header;
  const int W = display.width(), H = display.height();
  const int maxW = W - 32;
  // With a status icon, keep the text above it: reserve a strip at the bottom.
  const int top = NOTE_TOP;
  const int maxH = H - top - (status == STATUS_OK ? 10 : ICON_SIZE + 8);

  std::vector<std::string> lines;
  const uint8_t *font = FONTS[NFONTS - 1];
  int asc = 0, glyphH = 0, gap = 0, lineH = 0;
  for (size_t f = 0; f < NFONTS; f++) {
    u8g2.setFont(FONTS[f]);
    asc = u8g2.getFontAscent();
    glyphH = asc - u8g2.getFontDescent();
    gap = max(2, glyphH / 10);
    lineH = glyphH + gap;
    lines = dn::wrapText(msg, maxW, measureUtf8);
    font = FONTS[f];
    int blockH = (int)lines.size() * lineH - gap;
    if (blockH <= maxH) { Serial.printf("font %u fits: %u lines\n", (unsigned)f, (unsigned)lines.size()); break; }
    if (f == NFONTS - 1) {
      size_t maxLines = (maxH + gap) / lineH;
      if (maxLines < 1) maxLines = 1;
      if (lines.size() > maxLines) {
        lines.resize(maxLines);
        lines.back() = dn::ellipsize(lines.back(), maxW, measureUtf8);
      }
      Serial.println("message truncated at smallest font");
    }
  }

  int blockH = (int)lines.size() * lineH - gap;
  int y0 = top + (maxH - blockH) / 2;
  display.setFullWindow();
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    u8g2.setFont(u8g2_font_helvR18_tf);
    if (measureUtf8(head.left) + measureUtf8(head.middle) + measureUtf8(head.right) + 24 > W) u8g2.setFont(u8g2_font_helvR14_tf);
    u8g2.setCursor(8, HEADER_BASELINE);
    u8g2.print(head.left.c_str());
    u8g2.setCursor((W - measureUtf8(head.middle)) / 2, HEADER_BASELINE);
    u8g2.print(head.middle.c_str());
    u8g2.setCursor(W - 8 - measureUtf8(head.right), HEADER_BASELINE);
    u8g2.print(head.right.c_str());
    display.drawFastHLine(8, RULE_Y, W - 16, GxEPD_BLACK);
    u8g2.setFont(font);
    for (size_t i = 0; i < lines.size(); i++) {
      int w = u8g2.getUTF8Width(lines[i].c_str());
      u8g2.setCursor((W - w) / 2, y0 + (int)i * lineH + asc);
      u8g2.print(lines[i].c_str());
    }
    if (status != STATUS_OK)
      display.drawBitmap(8, H - ICON_SIZE - 6, status == STATUS_NO_WIFI ? ICON_WIFI_OFF : ICON_BUG,
                         ICON_SIZE, ICON_SIZE, GxEPD_BLACK);
  } while (display.nextPage());
  display.hibernate();
  prefs.putUChar("icon", status);
}

// Someone asked for a check: say it is running. The status icon shares the corner, so it gives way.
void drawChecking() {
  ensureDisplay(true);
  const Status on = (Status)prefs.getUChar("icon", STATUS_OK);
  const uint8_t *was = on == STATUS_NO_WIFI ? ICON_WIFI_OFF : on == STATUS_ERROR ? ICON_BUG : nullptr;
  prefs.putUInt("sig", 0);                      // the check ends with a full redraw, which removes the icon
  dn::showBusy(display.epd2, was, ICON_CHECKING, 8, display.height() - ICON_SIZE - 6, ICON_SIZE);
  display.hibernate();
  Serial.println("checking icon shown");
}

// Shown while the settings page is open.
void drawSettingsScreen() {
  ensureDisplay();
  const int W = display.width();
  display.setFullWindow();
  prefs.putUChar("icon", STATUS_OK);
  prefs.putUInt("sig", 0);                      // so the note is redrawn afterwards
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    u8g2.setFont(u8g2_font_fub30_tf);
    const char *title = "Change settings";
    u8g2.setCursor((W - u8g2.getUTF8Width(title)) / 2, 55);
    u8g2.print(title);
    u8g2.setFont(u8g2_font_helvB18_tf);
    u8g2.setCursor(36, 112);
    u8g2.print("1. On your phone, join the Wi-Fi network:  DadNotes-Setup");
    u8g2.setCursor(36, 152);
    u8g2.print("2. Open 192.168.4.1 and tap Setup.");
    u8g2.setCursor(36, 192);
    u8g2.print("3. Change the link, buttons or language, then tap Save.");
    u8g2.setCursor(36, 228);                    // above the corner where the checking icon goes
    u8g2.print("Closes by itself after 5 minutes.");
  } while (display.nextPage());
  display.hibernate();
}

void drawSetupScreen() {
  ensureDisplay();
  const int W = display.width();
  display.setFullWindow();
  prefs.putUChar("icon", STATUS_OK);
  prefs.putUInt("sig", 0);                      // so the note is redrawn afterwards
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    u8g2.setForegroundColor(GxEPD_BLACK);
    u8g2.setFont(u8g2_font_fub30_tf);
    const char *title = "Let's get connected";
    const int GAP = 22;                                                    // space between the logo and the title
    const int tw = u8g2.getUTF8Width(title);
    const int x0 = (W - (LOGO_W + GAP + tw)) / 2;                          // logo + title centred together
    display.drawBitmap(x0, 14, LOGO_BITS, LOGO_W, LOGO_H, GxEPD_BLACK);    // the logo (note with a mustache)
    u8g2.setCursor(x0 + LOGO_W + GAP, 55);
    u8g2.print(title);
    u8g2.setFont(u8g2_font_helvB18_tf);
    u8g2.setCursor(36, 115);
    u8g2.print("1. On your phone, join the Wi-Fi network:  DadNotes-Setup");
    u8g2.setCursor(36, 160);
    u8g2.print("2. A setup page opens. (If not, visit 192.168.4.1)");
    u8g2.setCursor(36, 205);
    u8g2.print("3. Pick the home Wi-Fi and paste the Google Sheet link.");
  } while (display.nextPage());
  display.hibernate();
}

// ---------- settings ----------
void loadSettings() {
  const uint8_t mode = prefs.getUChar("mode", (uint8_t)dn::Mode::LookBack);
  const uint8_t lang = prefs.getUChar("lang", (uint8_t)dn::Lang::English);
  gMode = mode < 3 ? (dn::Mode)mode : dn::Mode::LookBack;
  gLang = lang < 3 ? (dn::Lang)lang : dn::Lang::English;
}

// Reads the two choices out of the form the setup page just posted.
void saveChoices(WiFiManager &wm) {
  gMode = (dn::Mode)dn::parseChoice(wm.server->arg("mode").c_str(), (int)gMode, 3);
  gLang = (dn::Lang)dn::parseChoice(wm.server->arg("lang").c_str(), (int)gLang, 3);
  prefs.putUChar("mode", (uint8_t)gMode);
  prefs.putUChar("lang", (uint8_t)gLang);
  dn::writeSettingsHtml(gChoicesHtml, sizeof gChoicesHtml, gMode, gLang);
  Serial.printf("settings: mode %u, language %u\n", (unsigned)gMode, (unsigned)gLang);
}

// An empty field keeps the old link. A different sheet makes the saved copy wrong, so it goes.
void saveLink(String &url, const char *value) {
  String entered = value;
  entered.trim();
  if (!entered.length()) return;
  const String next = normalizeUrl(entered);
  if (next == url) return;
  url = next;
  prefs.putString("url", url);
  cacheClear();
  for (const char *key : {"msg", "date", "ndate"})
    if (prefs.isKey(key)) prefs.remove(key);
}

// ---------- what to show ----------
// Today in US Eastern as yyyymmdd, or 0 when the clock was never set (power was lost and no check has succeeded).
int todayKey() {
  const time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  if (t.tm_year + 1900 < 2024) return 0;
  return dn::dateKey(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}

// Builds the screen from the saved sheet and draws it only if something visible changed, so midnight redraws the
// header once and a long outage doesn't flash the panel every 10 minutes. sheet: used in place of the saved copy.
void render(Status status, const std::string *sheet) {
  const int today = todayKey();
  dn::Screen screen;
  {
    std::string csv;
    if (!sheet && cacheLoad(csv)) sheet = &csv;
    if (sheet) {
      screen = dn::screenFor(*sheet, gLang, gMode, today, today ? gPos : prefs.getInt("ndate", 0));
    } else {                                     // nothing saved yet: the last note v1.7 kept, if any
      int y, m, d, date = 0;
      if (dn::parseDate(prefs.getString("date", "").c_str(), y, m, d)) date = dn::dateKey(y, m, d);
      const String last = prefs.getString("msg", "");
      screen.date = last.length() ? date : 0;
      screen.msg = last.length() ? std::string(last.c_str()) : dn::noNoteText(gLang);
      screen.header = dn::headerFor(gLang, today, screen.date, 0, 0);
    }
  }
  const uint32_t sig = dn::screenHash(screen);
  if (prefs.getUInt("sig", 0) == sig && prefs.getUChar("icon", STATUS_OK) == status) {
    Serial.println("screen unchanged; no redraw");
    return;
  }
  Serial.printf("drawing: %s | %s\n", screen.header.middle.c_str(), screen.msg.c_str());
  drawScreen(screen, status);
  prefs.putUInt("sig", sig);
  if (!gPos) prefs.putInt("ndate", screen.date);
}

void render(Status status) { render(status, nullptr); }

// ---------- buttons ----------
// Applies the presses queued since the last call; several quick dial presses end in one redraw.
// Returns true if there was any press.
bool serviceButtons() {
  bool any = false, moved = false;
  {
    std::string csv;
    bool loaded = false;
    for (Press p = nextPress(); p != Press::None; p = nextPress()) {
      any = true;
      if (p == Press::Check) { Serial.println("button: dial press"); gCheckWanted = true; continue; }
      if (p == Press::Settings) { Serial.println("button: MENU held"); gSettingsWanted = true; continue; }
      Serial.println(p == Press::Back ? "button: dial up (back)" : "button: dial down (forward)");
      if (gMode == dn::Mode::DateOnly) continue;
      const int today = todayKey();
      if (!loaded) loaded = cacheLoad(csv);
      if (!today || !loaded) { gCheckWanted = true; continue; }   // no date or no sheet yet: check instead
      gPos = dn::stepPosition(csv, today, gMode, gPos, p == Press::Back ? -1 : 1);
      gReturnAt = (int64_t)time(nullptr) + RETURN_SECONDS;
      moved = true;
    }
  }
  if (moved) render((Status)prefs.getUChar("icon", STATUS_OK));
  return any;
}

// A button woke the board: no Wi-Fi, only the saved sheet.
void browse() {
  uint32_t last = millis();
  while (millis() - last < BROWSE_AWAKE_MS && !gCheckWanted && !gSettingsWanted) {
    if (serviceButtons()) last = millis();
    delay(10);
  }
}

// ---------- network ----------
// Accepts a normal Google Sheets share/edit link and turns it into the CSV export link.
String normalizeUrl(const String &u) { return String(dn::normalizeSheetUrl(u.c_str()).c_str()); }

// Appends the HTTP body to a std::string (works with chunked responses), refusing to grow past MAX_CSV_BYTES.
struct StringSink : public Stream {
  std::string *s;
  bool overflow = false;
  explicit StringSink(std::string *target) : s(target) {}
  int available() override { return 0; }      // write-only; the Stream read side is unused
  int read() override { return -1; }
  int peek() override { return -1; }
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t *buf, size_t n) override {
    if (s->size() + n > MAX_CSV_BYTES) { overflow = true; return 0; }
    s->append((const char *)buf, n);
    return n;
  }
};

bool fetchCsv(const String &url, std::string &body) {
  WiFiClientSecure client;
  client.useBuiltinCACertBundle();            // validate Google's certificate (needs correct time, so NTP runs first)
  HTTPClient http;
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);   // published sheets redirect to googleusercontent.com
  http.setTimeout(15000);
  if (!http.begin(client, url)) { Serial.println("http.begin failed (bad URL?)"); return false; }
  int code = http.GET();
  if (code != 200) { Serial.printf("download failed, HTTP %d\n", code); http.end(); return false; }
  body.clear();
  body.reserve(http.getSize() > 0 ? http.getSize() : 4096);
  StringSink sink(&body);
  const int result = http.writeToStream(&sink);
  http.end();
  if (sink.overflow) { Serial.println("CSV too large"); return false; }
  if (!dn::downloadComplete(result, body.size())) { Serial.printf("download cut off (%d)\n", result); return false; }
  Serial.printf("downloaded %u bytes\n", (unsigned)body.size());
  return true;
}

bool syncTime() {
  configTzTime(TZ_EASTERN, "pool.ntp.org", "time.nist.gov", "time.google.com");
  for (int i = 0; i < 40 && sntp_get_sync_status() != SNTP_SYNC_STATUS_COMPLETED; i++) delay(250);
  struct tm t;
  if (!getLocalTime(&t, 1000) || t.tm_year + 1900 < 2024) return false;
  return true;
}

// ---------- flow ----------
void wipeIfBootHeld() {
  pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);
  if (digitalRead(BOOT_BUTTON_PIN) != LOW) { Serial.println("BOOT not pressed"); return; }
  Serial.println("BOOT pressed: hold 3 s to wipe Wi-Fi");
  unsigned long t0 = millis();
  while (digitalRead(BOOT_BUTTON_PIN) == LOW && millis() - t0 < 3000) delay(20);
  if (digitalRead(BOOT_BUTTON_PIN) != LOW) {           // released early: just a wake-up press
    Serial.printf("BOOT released after %lu ms: not wiping\n", millis() - t0);
    return;
  }
  Serial.println("BOOT held: wiping Wi-Fi and sheet link");
  prefs.clear();
  loadSettings();                               // back to the default buttons and language
  cacheClear();
  gPos = 0;
  WiFi.mode(WIFI_STA);
  WiFiManager wm;
  wm.resetSettings();
  while (digitalRead(BOOT_BUTTON_PIN) == LOW) delay(20);
}

// Connect with saved credentials, or run the setup portal (first run / wiped). Returns true when online with a sheet URL.
bool connectOrConfigure(String &url) {
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(otaHost.c_str());
  WiFiManager wm;
  wm.setDebugOutput(false);
  wm.setConfigPortalTimeout(900);   // 15 min to finish setup on a phone
  wm.setConnectTimeout(20);
  wm.setTitle("Dad Notes");
  wm.setCustomHeadElement(PORTAL_HEAD);   // logo above the title on the setup page
  const char *menu[] = {"wifi"};            // only "Configure WiFi": no Exit/Info/Restart buttons (Exit left the panel asleep, portal closed)
  wm.setMenu(menu, 1);
  WiFiManagerParameter pUrl("csvurl", "Google Sheet link (the normal share link is fine)", url.c_str(), 400);
  wm.addParameter(&pUrl);
  dn::writeSettingsHtml(gChoicesHtml, sizeof gChoicesHtml, gMode, gLang);
  WiFiManagerParameter pChoices(gChoicesHtml);
  wm.addParameter(&pChoices);
  wm.setSaveParamsCallback([&wm]() { saveChoices(wm); });

  if (wm.getWiFiIsSaved() && url.length()) {
    for (int attempt = 1; attempt <= 1 + WIFI_RETRIES; attempt++) {
      WiFi.begin();
      for (int i = 0; i < 80 && WiFi.status() != WL_CONNECTED; i++) { delay(250); serviceButtons(); }   // 20 s per try
      if (WiFi.status() == WL_CONNECTED) { Serial.println("Wi-Fi connected"); return true; }
      Serial.printf("Wi-Fi connect failed (try %d of %d)\n", attempt, 1 + WIFI_RETRIES);
      WiFi.disconnect();                        // keeps the saved network; just drops the failed attempt
      delay(1000);
    }
    Serial.println("Wi-Fi unavailable; keeping last note");
    render(STATUS_NO_WIFI);
    return false;
  }

  Serial.println("Starting setup portal: " + String(AP_NAME));
  drawSetupScreen();
  wm.startConfigPortal(AP_NAME);
  saveLink(url, pUrl.getValue());
  buttonsClear();                               // presses made during setup mean nothing
  return WiFi.status() == WL_CONNECTED && url.length();
}

void runCycle(const String &url) {
  if (!syncTime()) { Serial.println("time sync failed; keeping last note"); render(STATUS_ERROR); return; }
  struct tm t;
  getLocalTime(&t, 0);
  Serial.printf("today (Eastern): %04d-%02d-%02d %02d:%02d\n", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                t.tm_hour, t.tm_min);

  Status status = STATUS_ERROR;
  std::string unsaved;                          // the download, only if it could not be saved
  {                                             // otherwise it is freed before drawing reads the saved copy
    std::string body;
    if (!fetchCsv(url, body)) Serial.println("keeping last note");
    else if (dn::looksLikeHtml(body))
      Serial.println("got a web page, not CSV. Is the sheet published to the web as CSV? keeping last note");
    else if (!dn::hasAnyDate(body))
      Serial.println("no readable dates in the sheet (expected date,message). keeping last note");
    else if (cacheSave(body)) status = STATUS_OK;
    else unsaved.swap(body);
  }
  render(status, unsaved.empty() ? nullptr : &unsaved);
}

void runOtaWindow() {
  ArduinoOTA.setHostname(otaHost.c_str());
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.onStart([]() { otaBusy = true; Serial.println("OTA start"); });
  ArduinoOTA.onEnd([]() { Serial.println("OTA done, rebooting"); });
  ArduinoOTA.onError([](ota_error_t e) { otaBusy = false; Serial.printf("OTA error %u\n", (unsigned)e); });
  ArduinoOTA.begin();
  Serial.printf("OTA window open for %u s (%s.local)\n", (unsigned)(OTA_WINDOW_MS / 1000), otaHost.c_str());
  uint32_t start = millis();
  while (otaBusy || millis() - start < OTA_WINDOW_MS) {
    ArduinoOTA.handle();
    if (!otaBusy) {
      serviceButtons();
      if (gCheckWanted || gSettingsWanted) break;
    }
    delay(5);
  }
  ArduinoOTA.end();
}

// One full check: join Wi-Fi, read the sheet, show it, and listen for updates for a minute.
// asked: a person is waiting for it, so say it is running. The 10-minute checks stay quiet.
void doCheck(bool asked) {
  if (asked) drawChecking();
  gCheckWanted = false;
  gPos = 0;                                     // a check returns to the current note
  String url = normalizeUrl(prefs.getString("url", ""));
  if (connectOrConfigure(url)) {
    runCycle(url);
    runOtaWindow();
  }
  gChecked = true;
}

// The settings page: the link and choices filled in, no Wi-Fi password to retype, nothing erased.
void openSettings() {
  gSettingsWanted = false;
  WiFi.mode(WIFI_STA);
  WiFiManager wm;
  if (!wm.getWiFiIsSaved()) return;             // the first-time setup covers this
  wm.setDebugOutput(false);
  wm.setTitle("Dad Notes");
  wm.setCustomHeadElement(PORTAL_HEAD);
  String url = normalizeUrl(prefs.getString("url", ""));
  WiFiManagerParameter pUrl("csvurl", "Google Sheet link (the normal share link is fine)", url.c_str(), 400);
  dn::writeSettingsHtml(gChoicesHtml, sizeof gChoicesHtml, gMode, gLang);
  WiFiManagerParameter pChoices(gChoicesHtml);
  wm.addParameter(&pUrl);
  wm.addParameter(&pChoices);
  bool saved = false;
  wm.setSaveParamsCallback([&]() { saveChoices(wm); saved = true; });
  wm.setConfigPortalBlocking(false);            // so the page can be closed as soon as it is saved
  wm.setParamsPage(true);
  const char *menu[] = {"param"};               // only "Setup"
  wm.setMenu(menu, 1);
  // The library also serves Wi-Fi, firmware upload and erase pages whatever the menu shows. Ours, added first, win.
  wm.setWebServerCallback([&wm]() {
    for (const char *path : {"/wifi", "/0wifi", "/wifisave", "/update", "/u", "/erase"})
      wm.server->on(path, [&wm]() { wm.server->send(403, "text/plain", "Not available here"); });
  });

  drawSettingsScreen();
  Serial.println("settings page open");
  wm.startConfigPortal(AP_NAME);
  const uint32_t start = millis();
  while (!saved && millis() - start < SETTINGS_TIMEOUT_MS) { wm.process(); delay(5); }
  for (const uint32_t done = millis(); saved && millis() - done < 1000;) { wm.process(); delay(5); }   // send "Saved"
  if (saved) saveLink(url, pUrl.getValue());
  Serial.println(saved ? "settings saved" : "settings page timed out");
  wm.stopConfigPortal();
  buttonsClear();                               // the same MENU press must not reopen the page
  gPos = 0;
}

void sleepNow() {
  if (gChecked) gNextCheckAt = (int64_t)time(nullptr) + SLEEP_MINUTES * 60;
  for (int i = 0; i < 250 && heldBits(); i++) delay(20);           // give a pressed button 5 s to be released
  const uint32_t secs = dn::sleepSeconds(time(nullptr), gPos, gReturnAt, gNextCheckAt);
  Serial.printf("sleeping %u s\n", (unsigned)secs);
  Serial.flush();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  digitalWrite(EPD_POWER, LOW);                 // panel keeps its image with no power
  gpio_hold_en((gpio_num_t)EPD_POWER);
  gpio_deep_sleep_hold_en();
  esp_sleep_enable_timer_wakeup(secs * 1000000ULL);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)BOOT_BUTTON_PIN, 0);   // pressing BOOT wakes it early
  const uint64_t mask = dn::wakeMask(gMode, browseBits(), otherBits(), heldBits());
  if (mask) esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_LOW);
  esp_deep_sleep_start();
}

void setup() {
  Serial.begin(115200);
  delay(100);
  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char suffix[8];
  snprintf(suffix, sizeof suffix, "%02x%02x", mac[4], mac[5]);
  otaHost = String("dad-notes-") + suffix;
  Serial.printf("\nDad Notes %s starting (%s)\n", FW_VERSION, otaHost.c_str());
  gpio_hold_dis((gpio_num_t)EPD_POWER);
  pinMode(EPD_POWER, OUTPUT);
  digitalWrite(EPD_POWER, LOW);                 // powered only while drawing
  prefs.begin("dadnotes", false);
  setenv("TZ", TZ_EASTERN, 1);                  // so the date is right even before, or without, a network sync
  tzset();
  if (!cacheBegin()) Serial.println("storage unavailable; browsing is off and the sheet is not kept");
  loadSettings();
  buttonsBegin();

  const esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  if (cause == ESP_SLEEP_WAKEUP_EXT1) {
    buttonsFromWake(esp_sleep_get_ext1_wakeup_status());
    browse();
  } else {
    if (cause != ESP_SLEEP_WAKEUP_TIMER) wipeIfBootHeld();         // BOOT or power-on
    doCheck(cause != ESP_SLEEP_WAKEUP_TIMER);
  }
  while (gCheckWanted || gSettingsWanted || buttonsPending()) {
    if (gSettingsWanted) { openSettings(); doCheck(true); }       // the note comes back
    else if (gCheckWanted) doCheck(true);
    else browse();
  }
  sleepNow();
}

void loop() {}
