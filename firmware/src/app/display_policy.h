#pragma once

// Backlight policy: the saved brightness, temporary dimming (night window, low battery) and the BOOT button's steps.
// Requested versus applied stays explicit: brightness() is what the user set (saved in NVS by the caller), dim() the
// temporary cap, applied() what the backlight shows. No hardware here; runs in the UI task.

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

}  // namespace app
