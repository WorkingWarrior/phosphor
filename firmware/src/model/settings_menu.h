#pragma once

// The settings page's interaction rules (batch 3e): which rows of the item list show, what a tap does, how the stepped
// values step. Pure: the caller (the page's glue) owns the items, applies the values and saves them; the geometry comes
// from the screen's layout (ui/screens/settings_screen.h), passed in.

#include <cstdint>

namespace model {
struct SettingsView;
}

namespace model::settings_menu {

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

// ---------------------------------------------------------------------------------------------------------------------
// The page itself (settings_items.cpp): the items, their values and what changing them does. Swipe up/down walks the
// list; Help holds the gesture tutorial; Wi-Fi and About say where the phone settings live.
// ---------------------------------------------------------------------------------------------------------------------

void view(SettingsView &v);  // what the page shows (ui/screens/settings_screen draws it)
const char *alert();  // the banner over the page (the Wi-Fi hold asking for a second hold), or nullptr
void tap(int x, int y);
void step(int dir);   // +1 = next item, -1 = previous
void select(int item, int help_page = 0);  // HTTP /cmd menu: for screenshots
void hold();          // long press: on the Wi-Fi view, "change Wi-Fi" (asks to hold again within 5 s)
bool busy();          // something changes on its own (a lookup, a note): redraw often
void tick();          // every loop: saves a city picked from the list once the stepping stops

int cycleMin();       // auto page: minutes between the ambient pages, 0 = off
bool holidays();      // holiday lights on the snow page: by the date (Dec 1 - Jan 6), always or never
void setHolidays(int mode);  // 0 = by date, 1 = always, 2 = never

}  // namespace model::settings_menu
