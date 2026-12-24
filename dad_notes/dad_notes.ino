// Dad Notes — shows today's message from a published Google Sheet (CSV) on the
// Elecrow CrowPanel ESP32-S3 5.79" e-paper (792x272, B/W).
//
// Every 10 min: wake -> Wi-Fi -> NTP (US Eastern) -> download CSV -> find today's row ->
// redraw only if it changed -> stay awake 60 s for OTA -> deep sleep.
// No row for today (or any failure) => the last note stays on screen.
//
// Design: docs/superpowers/specs/2026-12-19-dad-notes-design.md
// Pure logic (CSV, dates, wrapping): notes_logic.h (unit-tested on the Mac with tests/run.sh).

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

// OTA password: ./install.sh writes a random one to secrets.h (git-ignored). Building by hand without it
// falls back to a well-known default, so change it (see secrets.h.example) if the panel is on a shared network.
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef OTA_PASSWORD
#define OTA_PASSWORD "dadnotes"
#endif

// ---------- settings ----------
constexpr const char *FW_VERSION = "1.7";                   // shown in the boot log; bump on each release
constexpr uint32_t SLEEP_MINUTES = 10;                      // wake every 10 minutes
constexpr uint64_t SLEEP_US = SLEEP_MINUTES * 60ULL * 1000000ULL;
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
Preferences prefs;               // namespace "dadnotes": url, msg, date, shown (0 none/setup, 1 message, 2 placeholder), icon (Status on screen)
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
void ensureDisplay() {
  if (displayReady) return;
  digitalWrite(EPD_POWER, HIGH);
  delay(50);
  SPI.begin(EPD_SCK, -1, EPD_MOSI, EPD_CS);
  display.epd2.selectSPI(SPI, SPISettings(4000000, MSBFIRST, SPI_MODE0));
  display.init(115200, true, 2, false);
  display.setRotation(0);   // 792 wide x 272 tall
  u8g2.begin(display);
  u8g2.setFontMode(1);
  u8g2.setForegroundColor(GxEPD_BLACK);
  u8g2.setBackgroundColor(GxEPD_WHITE);
  displayReady = true;
}

int measureUtf8(const std::string &s) { return u8g2.getUTF8Width(s.c_str()); }

// Pick the largest font whose wrapped text fits, center it. At the smallest size, truncate with "...".
void drawMessage(const std::string &msg, Status status) {
  ensureDisplay();
  const int W = display.width(), H = display.height();
  const int maxW = W - 32;
  // With a status icon, keep the text above it: reserve a strip at the bottom.
  const int top = status == STATUS_OK ? 10 : 6;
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

void drawSetupScreen() {
  ensureDisplay();
  const int W = display.width();
  display.setFullWindow();
  prefs.putUChar("icon", STATUS_OK);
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

// Adds or removes the status icon, keeping the last note. Redraws only when the status changes, so a long outage
// doesn't flash the screen every 10 minutes.
void showStatus(Status status) {
  if (prefs.getUChar("icon", STATUS_OK) == status) return;
  String last = prefs.getString("msg", "");
  drawMessage(last.length() ? last.c_str() : "No note yet", status);
  prefs.putUChar("shown", last.length() ? 1 : 2);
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
  http.writeToStream(&sink);
  http.end();
  if (sink.overflow) { Serial.println("CSV too large"); return false; }
  Serial.printf("downloaded %u bytes\n", (unsigned)body.size());
  return !body.empty();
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

  if (wm.getWiFiIsSaved() && url.length()) {
    for (int attempt = 1; attempt <= 1 + WIFI_RETRIES; attempt++) {
      WiFi.begin();
      for (int i = 0; i < 80 && WiFi.status() != WL_CONNECTED; i++) delay(250);   // up to 20 s per try
      if (WiFi.status() == WL_CONNECTED) { Serial.println("Wi-Fi connected"); return true; }
      Serial.printf("Wi-Fi connect failed (try %d of %d)\n", attempt, 1 + WIFI_RETRIES);
      WiFi.disconnect();                        // keeps the saved network; just drops the failed attempt
      delay(1000);
    }
    Serial.println("Wi-Fi unavailable; keeping last note");
    showStatus(STATUS_NO_WIFI);
    return false;
  }

  Serial.println("Starting setup portal: " + String(AP_NAME));
  prefs.putUChar("shown", 0);
  drawSetupScreen();
  wm.startConfigPortal(AP_NAME);
  String entered = pUrl.getValue();
  entered.trim();
  if (entered.length()) { url = normalizeUrl(entered); prefs.putString("url", url); }
  return WiFi.status() == WL_CONNECTED && url.length();
}

void runCycle(const String &url) {
  if (!syncTime()) { Serial.println("time sync failed; keeping last note"); showStatus(STATUS_ERROR); return; }
  struct tm t;
  getLocalTime(&t, 0);
  int y = t.tm_year + 1900, m = t.tm_mon + 1, d = t.tm_mday;
  char dateStr[16];
  snprintf(dateStr, sizeof dateStr, "%04d-%02d-%02d", y, m, d);
  Serial.printf("today (Eastern): %s %02d:%02d\n", dateStr, t.tm_hour, t.tm_min);

  std::string body;
  if (!fetchCsv(url, body)) { Serial.println("keeping last note"); showStatus(STATUS_ERROR); return; }
  if (dn::looksLikeHtml(body)) {
    Serial.println("got a web page, not CSV. Is the sheet published to the web as CSV? keeping last note");
    showStatus(STATUS_ERROR);
    return;
  }
  if (!dn::hasAnyDate(body)) {
    Serial.println("no readable dates in the sheet (expected date,message). keeping last note");
    showStatus(STATUS_ERROR);
    return;
  }

  String stored = prefs.getString("msg", "");
  uint8_t shown = prefs.getUChar("shown", 0);
  std::string msg;
  if (dn::findTodayMessage(body, y, m, d, msg)) {
    if (shown == 1 && stored == msg.c_str()) {
      Serial.println("today's note unchanged; no redraw");
      showStatus(STATUS_OK);                        // clears an earlier icon, if any
    } else {
      Serial.printf("new note: %s\n", msg.c_str());
      drawMessage(msg, STATUS_OK);
      prefs.putString("msg", msg.c_str());
      prefs.putString("date", dateStr);
      prefs.putUChar("shown", 1);
    }
  } else {
    Serial.println("no entry for today");
    if (shown != 1 && stored.length()) {            // screen shows setup text: put the last note back
      drawMessage(stored.c_str(), STATUS_OK);
      prefs.putUChar("shown", 1);
    } else if (shown == 0 && stored.isEmpty()) {    // nothing ever shown
      drawMessage("No note yet", STATUS_OK);
      prefs.putUChar("shown", 2);
    } else {
      showStatus(STATUS_OK);
    }
  }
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
  while (otaBusy || millis() - start < OTA_WINDOW_MS) { ArduinoOTA.handle(); delay(5); }
  ArduinoOTA.end();
}

void sleepNow() {
  Serial.printf("sleeping %u min\n", (unsigned)SLEEP_MINUTES);
  Serial.flush();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  digitalWrite(EPD_POWER, LOW);                 // panel keeps its image with no power
  gpio_hold_en((gpio_num_t)EPD_POWER);
  gpio_deep_sleep_hold_en();
  esp_sleep_enable_timer_wakeup(SLEEP_US);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)BOOT_BUTTON_PIN, 0);   // pressing BOOT wakes it early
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

  wipeIfBootHeld();
  String url = normalizeUrl(prefs.getString("url", ""));
  if (connectOrConfigure(url)) {
    runCycle(url);
    runOtaWindow();
  }
  sleepNow();
}

void loop() {}
