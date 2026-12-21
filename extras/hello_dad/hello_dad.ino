// Hello Dad — first bring-up test for the Elecrow CrowPanel ESP32-S3 5.79" e-paper (DIS08792E)
// Panel: 792x272 B/W, SSD1683 (Good Display GDEY0579T93 equivalent) via GxEPD2.
// Fonts: U8g2 through U8g2_for_Adafruit_GFX.

#include <SPI.h>
#include <GxEPD2_BW.h>
#include <U8g2_for_Adafruit_GFX.h>

// ---- CrowPanel 5.79" e-paper pin map ----
constexpr int EPD_POWER = 7;   // panel power rail switch, must be HIGH before the panel responds
constexpr int EPD_SCK   = 12;
constexpr int EPD_MOSI  = 11;
constexpr int EPD_CS    = 45;
constexpr int EPD_DC    = 46;
constexpr int EPD_RST   = 47;
constexpr int EPD_BUSY  = 48;

// Full-frame buffer: 792*272/8 = ~27 KB, fits in normal heap.
GxEPD2_BW<GxEPD2_579_GDEY0579T93, GxEPD2_579_GDEY0579T93::HEIGHT> display(
    GxEPD2_579_GDEY0579T93(EPD_CS, EPD_DC, EPD_RST, EPD_BUSY));
U8G2_FOR_ADAFRUIT_GFX u8g2;

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\nHello Dad test starting");

  pinMode(EPD_POWER, OUTPUT);
  digitalWrite(EPD_POWER, HIGH);
  delay(50);

  SPI.begin(EPD_SCK, -1, EPD_MOSI, EPD_CS);
  display.epd2.selectSPI(SPI, SPISettings(4000000, MSBFIRST, SPI_MODE0));
  display.init(115200, true, 2, false);   // serial diag, initial full refresh, 2 ms reset pulse
  display.setRotation(0);                 // 792 wide x 272 tall

  u8g2.begin(display);
  u8g2.setFontMode(1);                    // transparent background
  u8g2.setForegroundColor(GxEPD_BLACK);
  u8g2.setBackgroundColor(GxEPD_WHITE);

  const char *msg = "Hello Dad";
  u8g2.setFont(u8g2_font_logisoso58_tf);  // largest logisoso with full letters (92/78/62 are digits-only)
  int16_t w = u8g2.getUTF8Width(msg);
  int16_t ascent = u8g2.getFontAscent();
  int16_t descent = u8g2.getFontDescent();   // negative
  int16_t h = ascent - descent;
  int16_t x = (display.width() - w) / 2;
  int16_t y = (display.height() - h) / 2 + ascent;
  Serial.printf("text w=%d h=%d at (%d,%d), display %dx%d\n", w, h, x, y, display.width(), display.height());

  display.setFullWindow();
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    u8g2.setCursor(x, y);
    u8g2.print(msg);
    display.drawRect(0, 0, display.width(), display.height(), GxEPD_BLACK);  // border to see the true edges
  } while (display.nextPage());

  display.hibernate();
  Serial.println("Done. Screen should show: Hello Dad");
}

void loop() {}
