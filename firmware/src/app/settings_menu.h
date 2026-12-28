#pragma once

// The settings page's interaction rules (batch 3e): which rows of the item list show, what a tap does, how the stepped
// values step. Pure: the caller (the page's glue) owns the items, applies the values and saves them; the geometry comes
// from the screen's layout (ui/screens/settings_screen.h), passed in.

#include <cstdint>

namespace app::settings_menu {

constexpr int ROWS = 5;  // list rows on screen

// The first row shown: the selected item kept in the middle where the list allows.
int listTop(int sel, int count);

struct Layout {
  int list_right;   // a tap left of this picks a row
  int row_y, row_h;  // the first row's cells, the row pitch
  int panel_mid;    // halves of the panel (help pages: back / next)
  int zone_l, zone_r;  // value panel: back left of zone_l, next right of zone_r, the value between
};

enum class Tap : uint8_t { Row, Back, Next, Value, None };
struct TapResult {
  Tap what = Tap::None;
  int item = 0;  // Row: the item tapped
};

// halves: the panel is two halves (help pages); fixed: the panel takes no taps (Wi-Fi, About).
TapResult tap(const Layout &l, int sel, int count, int x, int y, bool halves, bool fixed);

// Brightness in steps of ten (5..100): up to the next ten, down to the ten below.
int brightnessStep(int pct, int dir);
// Auto page minutes over the offered choices (0 = off); an unknown value steps from the first.
int cycleStep(int minutes, int dir);
// dir steps through n choices, wrapping.
int wrapStep(int i, int dir, int n);

}  // namespace app::settings_menu
