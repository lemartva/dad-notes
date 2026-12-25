// The "checking" icon. It updates only its own corner, so the note stays on the panel without a flash.
#pragma once
#include <cstdint>

namespace dn {

// Draws busy (size x size, 1 = black) at x,y. was: the status icon already there, or nullptr.
// The panel only drives pixels that differ between its previous and current buffers, and both are random after
// sleep, so both start all white. The caller must redraw the whole screen afterwards: that removes the icon.
template <class Panel>
void showBusy(Panel &panel, const uint8_t *was, const uint8_t *busy, int x, int y, int size) {
  panel.writeScreenBufferAgain(0xFF);
  if (was) panel.writeImageAgain(was, x, y, size, size, true, false, true);
  panel.writeImage(busy, x, y, size, size, true, false, true);
  panel.refresh(x, y, size, size);
}

}  // namespace dn
