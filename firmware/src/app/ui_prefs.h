#pragma once
// Two page settings kept in NVS "ui" (moved unchanged from the settings page, now main/pages/SettingsUi.cpp): the auto page's
// minutes and the snow page's holiday lights.
namespace app::ui_prefs {

int cycleMin();             // 0 = off; read once
void setCycleMin(int min);
int holidaysMode();         // 0 = by the date, 1 = always, 2 = never; read once
void setHolidays(int mode);
bool holidaysNow();         // the lights are on now (by the date: Dec 1 - Jan 6, once the clock is set)

}  // namespace app::ui_prefs
