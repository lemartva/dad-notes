// Button check for the Elecrow CrowPanel ESP32-S3 5.79" e-paper. Open the serial monitor at 115200 baud.
// Press each button and read its GPIO number. After 30 s of quiet the board deep sleeps; the dial and MENU wake it.
#include <driver/rtc_io.h>
#include <esp_sleep.h>

constexpr int PINS[] = {1, 2, 4, 5, 6};     // EXIT, MENU, dial down, dial press, dial up (Elecrow's numbering)
constexpr int WAKE_PINS[] = {2, 4, 5, 6};
constexpr uint32_t QUIET_MS = 30000;

volatile uint32_t pressed = 0;              // one bit per GPIO number
volatile uint32_t lastEdge[8] = {0};
uint32_t lastPress = 0;

void IRAM_ATTR onFall(void *arg) {
  int pin = (int)(intptr_t)arg;
  uint32_t now = millis();
  if (now - lastEdge[pin] > 200) pressed |= 1u << pin;
  lastEdge[pin] = now;
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.printf("\nbutton test: wake cause %d, ext1 bits 0x%llx\n", (int)esp_sleep_get_wakeup_cause(),
                (unsigned long long)esp_sleep_get_ext1_wakeup_status());
  for (int pin : PINS) {
    rtc_gpio_deinit((gpio_num_t)pin);
    pinMode(pin, INPUT);
  }
  delay(10);
  for (int pin : PINS) Serial.printf("idle GPIO%d = %d\n", pin, digitalRead(pin));
  for (int pin : PINS) attachInterruptArg(pin, onFall, (void *)(intptr_t)pin, FALLING);
  lastPress = millis();
}

void loop() {
  uint32_t bits = pressed;
  if (bits) {
    pressed &= ~bits;
    lastPress = millis();
    for (int pin : PINS)
      if (bits & (1u << pin)) Serial.printf("pressed GPIO%d\n", pin);
  }
  if (millis() - lastPress > QUIET_MS) {
    uint64_t mask = 0;
    for (int pin : WAKE_PINS) mask |= 1ULL << pin;
    Serial.println("sleeping");
    Serial.flush();
    esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_LOW);
    esp_sleep_enable_timer_wakeup(120ULL * 1000000ULL);
    esp_deep_sleep_start();
  }
  delay(10);
}
