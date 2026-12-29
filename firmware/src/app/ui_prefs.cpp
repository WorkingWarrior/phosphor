#include "ui_prefs.h"
#include <time.h>
#include <algorithm>
#include "../core/Prefs.h"

namespace app::ui_prefs {

namespace {
Prefs prefs;
bool prefs_open = false;
int cycle_min = -1;  // -1 = not read yet
int xmas = -1;       // -1 = not read yet

void openPrefs()
{
  if (prefs_open) return;
  prefs.begin("ui", false);
  prefs_open = true;
}
}  // namespace

int cycleMin()
{
  if (cycle_min < 0) {
    openPrefs();
    cycle_min = prefs.getUChar("cycle", 0);
  }
  return cycle_min;
}

void setCycleMin(int min)
{
  cycle_min = min;
  openPrefs();
  prefs.putUChar("cycle", cycle_min);
}

int holidaysMode()
{
  if (xmas < 0) {
    openPrefs();
    xmas = prefs.getUChar("xmas", 0);
  }
  return xmas;
}

void setHolidays(int mode)
{
  xmas = std::clamp(mode, 0, 2);
  openPrefs();
  prefs.putUChar("xmas", xmas);
}

bool holidaysNow()
{
  int m = holidaysMode();
  if (m) return m == 1;
  time_t t = time(nullptr);
  if (t < 1700000000) return false;  // clock not set yet
  struct tm tm;
  localtime_r(&t, &tm);
  return tm.tm_mon == 11 || (tm.tm_mon == 0 && tm.tm_mday <= 6);  // Dec 1 - Jan 6
}

}  // namespace app::ui_prefs
