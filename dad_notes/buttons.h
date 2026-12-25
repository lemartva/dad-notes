// The dial and MENU button of the CrowPanel. Presses are caught by interrupts and queued, so one made while the
// panel is busy downloading or redrawing is not lost. All buttons read low when pressed.
#pragma once
#include <Arduino.h>
#include <driver/rtc_io.h>

// Elecrow's numbering, from their 5.79" key example. extras/button_test prints what your panel really does.
constexpr int PIN_BACK = 6;      // dial up
constexpr int PIN_FORWARD = 4;   // dial down
constexpr int PIN_PRESS = 5;     // dial press
constexpr int PIN_MENU = 2;
constexpr int BUTTON_PINS[] = {PIN_BACK, PIN_FORWARD, PIN_PRESS, PIN_MENU};
constexpr uint32_t QUIET_MS = 50;          // contact bounce is shorter than this
constexpr uint32_t MENU_HOLD_MS = 3000;

enum class Press : uint8_t { None, Back, Forward, Check, Settings };

static volatile uint8_t pressQueue[16];
static volatile uint8_t pressHead = 0, pressTail = 0;
static volatile uint32_t lastEdge[4] = {0};
static volatile uint32_t menuDownAt = 0, menuUpAt = 0;

static void IRAM_ATTR queuePress(Press p) {
  const uint8_t next = (pressHead + 1) % sizeof pressQueue;
  if (next == pressTail) return;                       // full: that many presses change nothing
  pressQueue[pressHead] = (uint8_t)p;
  pressHead = next;
}

static void IRAM_ATTR onButton(void *arg) {
  const int i = (int)(intptr_t)arg;
  const uint32_t now = millis();
  const bool quiet = now - lastEdge[i] >= QUIET_MS;
  lastEdge[i] = now;
  if (digitalRead(BUTTON_PINS[i]) != LOW) {
    if (BUTTON_PINS[i] == PIN_MENU) menuUpAt = now;
    return;
  }
  if (!quiet) return;
  if (BUTTON_PINS[i] == PIN_MENU) menuDownAt = now;
  static const Press kinds[] = {Press::Back, Press::Forward, Press::Check, Press::Settings};
  queuePress(kinds[i]);
}

inline void buttonsBegin() {
  for (int i = 0; i < 4; i++) {
    rtc_gpio_deinit((gpio_num_t)BUTTON_PINS[i]);       // deep sleep leaves them as RTC pads
    pinMode(BUTTON_PINS[i], INPUT);                    // the board has its own pull-ups
    attachInterruptArg(BUTTON_PINS[i], onButton, (void *)(intptr_t)i, CHANGE);
  }
}

// The press that woke the board happened before the interrupts existed.
inline void buttonsFromWake(uint64_t ext1Bits) {
  if (ext1Bits & (1ULL << PIN_BACK)) queuePress(Press::Back);
  if (ext1Bits & (1ULL << PIN_FORWARD)) queuePress(Press::Forward);
  if (ext1Bits & (1ULL << PIN_PRESS)) queuePress(Press::Check);
  if (ext1Bits & (1ULL << PIN_MENU)) { menuDownAt = 0; menuUpAt = 0; queuePress(Press::Settings); }
}

inline bool buttonsPending() { return pressHead != pressTail; }
inline void buttonsClear() { pressTail = pressHead; }

// The oldest queued press. MENU counts only if it is (or was) held for 3 s; a shorter one is dropped.
inline Press nextPress() {
  while (pressHead != pressTail) {
    const Press p = (Press)pressQueue[pressTail];
    pressTail = (pressTail + 1) % sizeof pressQueue;
    if (p != Press::Settings) return p;
    while (digitalRead(PIN_MENU) == LOW && millis() - menuDownAt < MENU_HOLD_MS) delay(20);
    const bool held = digitalRead(PIN_MENU) == LOW || (menuUpAt > menuDownAt && menuUpAt - menuDownAt >= MENU_HOLD_MS);
    if (held) return p;
  }
  return Press::None;
}

inline uint64_t browseBits() { return (1ULL << PIN_BACK) | (1ULL << PIN_FORWARD); }
inline uint64_t otherBits() { return (1ULL << PIN_PRESS) | (1ULL << PIN_MENU); }
inline uint64_t heldBits() {
  uint64_t bits = 0;
  for (int pin : BUTTON_PINS)
    if (digitalRead(pin) == LOW) bits |= 1ULL << pin;
  return bits;
}
