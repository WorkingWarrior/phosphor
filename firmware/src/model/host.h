#pragma once

// What the presentation model reads from and asks of the parts it may not include (02 section 2: core/ beyond Str.h,
// hal/, ui/, ESP-IDF drivers), as a table of functions the composition root fills in, like the scenes' host
// (ui/scenes/host.h). Everything here runs in the UI task.

#include <cstdint>
#include <string>
#include "ui_model.h"
#include "views.h"

namespace model {

// The chip and memory facts the information page lists.
struct SystemFacts {
  const char *firmware;    // FW_VERSION
  int chip_rev;
  unsigned cpu_mhz;
  unsigned psram_free_kb, psram_total_kb, heap_free_kb;  // heap: internal RAM
};

struct Host {
  int64_t (*now_ms)();     // monotonic milliseconds since boot
  void (*changed)();       // something on screen changed: render the next loop
  // core: the device state the pages show
  void (*battery)(int &pct, float &volts, bool &charging);  // pct -1 = no reading yet
  std::string (*device_name)();  // the mDNS name
  std::string (*update_newer)();  // a newer release, "" when none
  const char *(*update_site)();
  bool (*net_up)();
  std::string (*wifi_ssid)();
  std::string (*ip)();
  int (*rssi)();
  void (*system)(SystemFacts &f);
  void (*reset_wifi)();    // a notice, then forget the network and open the setup portal (the BOOT 5 s hold's path)
  // the panel light (core/Board.h): -1 = no such control
  int (*brightness)();
  void (*set_brightness)(int pct, bool show_level);
  int (*display_on)();
  int (*dim_level)();
  void (*set_dim)(int pct);
  // the look (ui/theme, saved by app/settings/ThemePref)
  const char *(*theme_key)();   // "vfd", "c64", ...
  const char *(*theme_name)();  // as the settings page shows it
  void (*theme_step)(int dir);  // the next / previous theme, applied and saved
  bool (*theme_set)(const std::string &name);  // a key or an index; false when unknown
  bool (*natural_scenes)();
  void (*set_natural_scenes)(bool on);
  uint32_t (*clock_frame_ms)();  // the clock page's redraw period the theme asks for, 0 = the default
  // the pixel scenes (ui/scenes)
  void (*scene_tap)(Page page, int x, int y);
  void (*scene_hold)(Page page);
  void (*scene_tick)();  // every loop (the study room's timer)
  void (*snow)(const char *what);  // "globe" toggles the globe; "sleigh", "star", "deer" pass now
  // screen geometry for the hit tests (ui/screens)
  void (*settings_layout)(int &list_right, int &row_y, int &row_h, int &panel_mid, int &zone_l, int &zone_r);
  int (*menu_tile)(int tiles, int x);  // the tile under x, -1 for none
  bool (*score_reset_key)(int x, int y);  // the scoreboard's reset key (with a margin)
  uint8_t (*blackjack_spot)(int x, int y, bool one_button);  // ui::screens::BlackjackSpot
  int (*runner_scale)();  // pixels per runner world cell
  bool (*runner_animated)(const RunnerWorld &w);  // something in the world moves in sight (the game-over screen)
};

// Set once at start, before the first tick; the table must outlive the model.
void setHost(const Host &host);
const Host &host();

// The time of day as the device keeps it (core/Board.h DateTime, plus the weekday 0 = Sunday).
struct Time {
  int year = 2000, month = 1, day = 1, hour = 0, minute = 0, second = 0, weekday = 6;
};

}  // namespace model
