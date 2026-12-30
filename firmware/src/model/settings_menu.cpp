#include "settings_menu.h"

namespace model::settings_menu {

namespace {
constexpr uint8_t CYCLES[] = { 0, 1, 5, 15 };
constexpr int CYCLE_COUNT = sizeof(CYCLES) / sizeof(CYCLES[0]);
int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
}  // namespace

int listTop(int sel, int count)
{
  if (count <= ROWS) return 0;
  return clamp(sel - ROWS / 2, 0, count - ROWS);
}

TapResult tap(const Layout &l, int sel, int count, int x, int y, bool halves, bool fixed)
{
  TapResult r;
  if (x < l.list_right) {
    int row = clamp((y - l.row_y + l.row_h / 4) / l.row_h, 0, ROWS - 1);
    r.what = Tap::Row;
    r.item = clamp(listTop(sel, count) + row, 0, count - 1);
    return r;
  }
  if (fixed) return r;
  if (halves) {
    r.what = x < l.panel_mid ? Tap::Back : Tap::Next;
    return r;
  }
  r.what = x < l.zone_l ? Tap::Back : x > l.zone_r ? Tap::Next : Tap::Value;
  return r;
}

int brightnessStep(int pct, int dir)
{
  int to = dir > 0 ? (pct / 10 + 1) * 10 : ((pct + 9) / 10 - 1) * 10;
  return clamp(to, 5, 100);
}

int cycleStep(int minutes, int dir)
{
  int i = 0;
  while (i < CYCLE_COUNT && CYCLES[i] != minutes) i++;
  if (i == CYCLE_COUNT) i = 0;
  return CYCLES[wrapStep(i, dir, CYCLE_COUNT)];
}

int wrapStep(int i, int dir, int n) { return n > 0 ? ((i + dir) % n + n) % n : 0; }

}  // namespace model::settings_menu
