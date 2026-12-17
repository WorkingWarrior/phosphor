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

// The radio page (batch 3a): the station, what plays, the tuning dial, the genre presets and the visualizer.
struct RadioView {
  static constexpr int BANDS = 14, TRACE = 128, GROUPS = 7;
  enum class Eq : uint8_t { Bars, Peaks, Mirror, Vu, Scope };  // the visualizer look (NVS radio/eq)
  std::string channel, genre, station, time;  // "CH 03", "ROCK", the station's name, "HH:MM"
  std::string line;         // under the name: the stream title, "LIVE", "STOPPED · TAP TO PLAY", ...
  std::string line_narrow;  // the same in fewer cells (the machine fonts' 16 px cells)
  std::string volume_label; // "VOL"
  int volume = -1;          // 0..100 while it changes (shown instead of the line), else -1
  bool playing = false, failed = false;
  bool companion = true;    // the companion (dancers, cassette) sits left of the visualizer
  int station_index = 0, station_count = 1;
  int group = 0, groups = 0;
  std::string genres[GROUPS];  // the presets' keys, upper case
  Eq eq = Eq::Bars;
  uint8_t level[BANDS] = {}, peak[BANDS] = {};  // 0..10 (bars and peaks fall slowly)
  float needle[2] = {};     // VU needles 0..1 (with their ballistics)
  int8_t trace[TRACE] = {}; // the scope's wave, -100..100
};

// An ambient scene (aquarium, snow globe, fire, sea, wave, lava, hourglass, study): the picture is the scene's own
// (a pixel surface the board rasterises); the page adds the corner text and the theme's frame.
struct SceneView {
  std::string corner;      // the time (and the temperature); "" none
  int corner_y = 0;        // its top on the 640x172 screen; right-aligned 12 px from the right edge
  uint32_t corner_ink = 0; // 0xRRGGBB, chosen by the scene against its picture
  bool frame = true;       // the theme's border (the hourglass stands alone on black)
};

}  // namespace model
