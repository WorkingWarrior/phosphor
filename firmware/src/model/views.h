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

// The egg timer page (batch 3a).
struct TimerView {
  enum class State : uint8_t { Idle, Running, Paused, Done };
  std::string digits;      // " M:SS" or "MM:SS", five characters
  std::string title;       // "TIMER"
  std::string setting;     // "SET 10:00"
  std::string state_line;  // "TAP: START", "RUNNING", ...
  const char *buttons[5] = {};  // -1, +1, +5, +10 MIN and RESET (translated)
  State state = State::Idle;
  bool digits_lit = true;  // blink phase: paused or done blink the digits
  bool state_lit = true;   // done blinks the state line too
  bool armed = false;      // a time is set (the idle line says start, not pick)
  int progress = 0;        // 0..1000 of the set time gone
};

// The weather page (batch 3a). Sky follows the weather service's order.
enum class Sky : uint8_t { Unknown, Clear, PartCloud, Cloud, Fog, Drizzle, Rain, Shower, Snow, Storm };

struct WeatherView {
  bool valid = false;
  std::string temp;        // "%2d" or "--"
  std::string condition;   // the sky's name, or "WAIT"
  std::string hum_line, wind_line;  // "HUM 60%", "WIND 12"
  std::string compact_line;          // "60%  12 KM/H", when the condition takes the line
  Sky sky = Sky::Unknown;
  bool day = true;
  struct Day {
    bool shown = false;
    Sky sky = Sky::Unknown;
    std::string name, t_max;  // "WED", "12"
  } days[3];
};

}  // namespace model
