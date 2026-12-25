// The "checking" icon, drawn on a simulated panel. Like the real one after deep sleep, the fake starts with
// random controller memory, keeps its picture, and a partial update only drives pixels whose two buffers differ.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include "../dad_notes/busy.h"

static int fails = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); fails++; } } while (0)

constexpr int W = 64, H = 48, S = 16, X = 8, Y = 24;

struct Panel {                                   // true = black
  bool screen[H][W], current[H][W], previous[H][W];
  Panel() { for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { screen[y][x] = (x * 7 + y * 3) % 5 == 0;
                                                                      current[y][x] = rand() & 1; previous[y][x] = rand() & 1; } }
  void writeScreenBufferAgain(uint8_t value) {
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) current[y][x] = previous[y][x] = value == 0;
  }
  void put(bool (&buf)[H][W], const uint8_t *bits, int x0, int y0, int w, int h, bool invert) {
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) {
        const bool one = bits[y * (w / 8) + x / 8] & (0x80 >> (x % 8));
        buf[y0 + y][x0 + x] = invert ? one : !one;          // native bitmaps: 1 is white
      }
  }
  void writeImageAgain(const uint8_t *b, int x, int y, int w, int h, bool invert, bool, bool) {
    put(previous, b, x, y, w, h, invert);
    put(current, b, x, y, w, h, invert);
  }
  void writeImage(const uint8_t *b, int x, int y, int w, int h, bool invert, bool, bool) { put(current, b, x, y, w, h, invert); }
  void refresh(int, int, int, int) {
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (current[y][x] != previous[y][x]) screen[y][x] = current[y][x];
  }
};

static bool bit(const uint8_t *bits, int x, int y) { return bits[y * (S / 8) + x / 8] & (0x80 >> (x % 8)); }

int main() {
  uint8_t icon[S * S / 8], old[S * S / 8];
  memset(icon, 0, sizeof icon);
  memset(old, 0, sizeof old);
  for (int i = 0; i < S; i++) { icon[i * 2] = 0x3C; old[i * 2 + 1] = 0x0F; }

  for (const uint8_t *was : {(const uint8_t *)nullptr, (const uint8_t *)old}) {
    Panel panel, before = panel;
    if (was)                                     // a status icon is on the screen: its corner is all its own
      for (int y = 0; y < S; y++) for (int x = 0; x < S; x++) panel.screen[Y + y][X + x] = before.screen[Y + y][X + x] = bit(was, x, y);
    dn::showBusy(panel, was, icon, X, Y, S);

    int outside = 0, inside = 0;
    for (int y = 0; y < H; y++)
      for (int x = 0; x < W; x++) {
        const bool corner = x >= X && x < X + S && y >= Y && y < Y + S;
        if (!corner) { outside += panel.screen[y][x] != before.screen[y][x]; continue; }
        const bool want = bit(icon, x - X, y - Y) || (!was && before.screen[y][x]);   // text underneath stays
        inside += panel.screen[y][x] != want;
      }
    CHECK(outside == 0);                         // the note is left alone
    CHECK(inside == 0);                          // the icon appears, and replaces a status icon
  }

  if (fails == 0) printf("BUSY ICON TESTS PASSED\n");
  return fails ? 1 : 0;
}
