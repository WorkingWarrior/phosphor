#pragma once

// Backlight policy: the saved brightness, temporary dimming (night window, low battery) and the BOOT button's steps.
// Requested versus applied stays explicit: brightness() is what the user set (saved in NVS by app::display), dim() the
// temporary cap, applied() what the backlight shows. The class has no hardware (host-tested); app::display below
// applies it on the device. Runs in the UI task.

#include <cstdint>

namespace app {

class DisplayPolicy {
 public:
  static constexpr int MIN_PCT = 45;  // below this the backlight looks switched off (15% and 25% measured dark, V2)
  static constexpr int LEVELS[] = { 45, 60, 75, 90, 100 };  // BOOT steps, from MIN_PCT up
  static constexpr int LEVEL_COUNT = sizeof(LEVELS) / sizeof(LEVELS[0]);

  int brightness() const { return brightness_; }
  int dim() const { return dim_; }  // -1 = not dimmed
  int applied() const { return dim_ >= 0 && dim_ < brightness_ ? dim_ : brightness_; }

  // A hand on the brightness: saved level, ends any dimming.
  void setBrightness(int pct);
  // Dimming without saving (night, low battery); -1 ends it. Never below MIN_PCT.
  void setDim(int pct);
  // BOOT: one step along LEVELS from the nearest one; at either end the direction turns, so a dark room never jumps
  // straight to full light. Returns the new brightness (already set).
  int step();

 private:
  int brightness_ = 78;  // the factory duty (200 of 255) until a level is loaded or set
  int dim_ = -1;
  int dir_ = -1;         // BOOT walks the levels down to the dimmest, then back up
};

// The night dim window and the low-battery question, once a second. Inputs are plain values; the result says what to
// do: a new dim level (or none), and whether to ask the low-battery question.
class DimRules {
 public:
  struct In {
    bool in_night;           // the clock is inside the night window
    int night_dim_pct;       // settings
    int low_batt_pct, low_batt_dim_pct;
    bool charging;
    int batt_pct;            // -1 unknown
    float batt_v;
    int64_t uptime_ms;
    bool ringing, banner_on, display_on;
    int dim_now;             // the policy's dim() now: -1 when a hand ended the dimming
  };
  struct Out {
    bool set_dim = false;  // apply dim_pct (-1 ends the dimming)
    int dim_pct = -1;
    bool ask_low_batt = false;
  };

  Out tick(const In &in);
  // The user answered yes to the low-battery question: the level to dim to (until the next charge).
  int acceptLowBatt(int low_batt_dim_pct)
  {
    low_dim_ = true;
    return low_batt_dim_pct;
  }

 private:
  int level(const In &in) const { return low_dim_ ? in.low_batt_dim_pct : night_in_ ? in.night_dim_pct : -1; }
  bool night_in_ = false;  // edge detection: dim once per window
  bool armed_ = true;      // ask again only after a charge
  bool low_dim_ = false;   // the user said yes: stay dim until charging
};

// The screen on the device (02 5.4 "Display off/on"): the policy above applied to the backlight (hal/backlight.h),
// the screen off and on with its timing, the brightness overlay's time. The UI does the drawing (the CRT transition's
// frames, suspend and resume) through Host. UI task only; display_policy.cpp, on the device only.
// - Off: the picture collapses, the light goes out, the backlight supply is switched off; the board keeps running
//   (Wi-Fi, HTTP). On: the supply first, with the light dark, then the next picture comes in (unfolds in Degraded) and
//   the light comes up.
// - The panel itself is not put to sleep: the AXS15231B scans touch together with the display, and on the board
//   (2026-12-04, audit T3) both Sleep In and Display Off stopped its touch interrupt. A touch must wake the screen, and
//   with the converter off the screen is already fully dark (checked on the board).
namespace display {

constexpr int OFF_FADE_MS = 100;     // after the collapse the light fades out, then the backlight supply goes off
constexpr int LEVEL_SHOW_MS = 1500;  // the brightness overlay

struct Host {
  void (*redraw)();                        // the page must be drawn again (next loop)
  void (*render_now)();                    // draw the page now (the brightness overlay comes up at once)
  bool (*collapse_begin)(int64_t now_ms);  // the picture on the panel starts collapsing; false: nothing to collapse
  bool (*collapse_pump)(int64_t now_ms);   // the next collapse frame when due; true once the last one is sent
  bool (*collapsing)();
  int64_t (*collapse_due)();               // when the next collapse frame is due
  void (*collapse_stop)();                 // the screen came back on: a collapse stops where it is
  void (*suspend)();                       // no UI work while dark
  void (*resume)();
};

// The backlight's PWM and the saved brightness (NVS rlcd/bright). After the panel is up.
void begin(const Host &host);
bool on();
// A cut-off waiting for PWR keeps the screen dark (app/power.h): nothing lights until external power is proven.
void setOn(bool on);
void offNow();  // off, and the transition played to its end (power off, cut-off, night sleep: the board stops next)
// Every loop: the screen-off steps (nothing waits, so the loop and the HTTP requests it serves run on in between), the
// brightness overlay's end.
void tick(int64_t now_ms);
uint32_t waitMs(int64_t now_ms, uint32_t wait);  // wait, cut to the next of those steps
// A hand on the brightness: saved, ends any dimming; show_level: the overlay at once. With the screen off only stored.
void setBrightness(int pct, bool show_level = true);
int brightness();
void setDim(int pct);  // night mode, the low-battery prompt: not saved, never below the panel's minimum
int dim();
void step();           // BOOT: one step along DisplayPolicy::LEVELS
int level();           // the brightness while its overlay is up, -1 when it is not
bool takeUnfold();     // the next picture comes in with the power-on transition: true once
void light(uint32_t ms);  // the backlight to its level: at once (0) or fading over ms

}  // namespace display

}  // namespace app
