#pragma once
// What each native screen shows (02-target-architecture.md 4.4 "views"): plain values, texts already translated, built
// by the owner of the application state for the screen to draw. Pure C++, no LVGL.
#include <string>

namespace model {

struct ClockView {
  std::string time;        // "HH:MM" (24 h or 12 h, as set)
  int second = 0;
  std::string period;      // "24H", "AM" or "PM"
  bool h24 = true;
  std::string weekday, weekday_long, date;  // "WED", "WEDNESDAY", "16 DEC"
  std::string date_line;   // the one-line date ("WED 16 DEC")
  std::string alarm_time;  // "HH:MM"
  std::string alarm_label; // "ALARM", or "WAKE UP!" while it rings
  bool alarm_on = false, alarm_lit = false, ringing = false;
  bool cursor = false;     // the C64 cursor's blink phase
  int battery = -1;        // percent, -1: no battery reading
  bool charging = false;
  std::string update;      // a newer release's tag, empty if none
  std::string new_label;   // "NEW" (translated)
  std::string update_line; // "NEW v1.2.0" (translated), the C64's notice
  std::string batt_label;  // "BATT " (translated)
};

}  // namespace model
