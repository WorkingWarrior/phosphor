#include "display_policy.h"
#include <algorithm>
#include <cstdlib>

namespace app {

constexpr int DisplayPolicy::LEVELS[];

void DisplayPolicy::setBrightness(int pct)
{
  dim_ = -1;  // a hand on the brightness wins over night mode / low-battery dimming
  brightness_ = std::clamp(pct, MIN_PCT, 100);
}

void DisplayPolicy::setDim(int pct) { dim_ = pct < 0 ? -1 : std::clamp(pct, MIN_PCT, 100); }

int DisplayPolicy::step()
{
  int i = 0;
  for (int k = 1; k < LEVEL_COUNT; k++) {
    if (std::abs(LEVELS[k] - brightness_) < std::abs(LEVELS[i] - brightness_)) i = k;
  }
  if (i + dir_ < 0 || i + dir_ >= LEVEL_COUNT) dir_ = -dir_;
  setBrightness(LEVELS[i + dir_]);
  return brightness_;
}

DimRules::Out DimRules::tick(const In &in)
{
  Out o;
  int dim = in.dim_now;  // what the backlight has, after what this tick already decided
  auto set = [&](int pct) {
    o.set_dim = true;
    o.dim_pct = dim = pct;
  };
  if (in.in_night != night_in_) {
    night_in_ = in.in_night;
    if (night_in_) {
      set(low_dim_ ? in.low_batt_dim_pct : in.night_dim_pct);
    } else if (dim >= 0) {  // still dim from the night (not a hand change): back to the saved level
      set(level(in));
    }
  }
  if (in.charging) {
    armed_ = true;
    if (low_dim_) {  // charged (or plugged in): the low-battery dimming ends
      low_dim_ = false;
      if (dim >= 0) set(level(in));
    }
  } else if (armed_ && in.batt_pct >= 0 && in.batt_pct < in.low_batt_pct && in.batt_v >= 3.2f && in.uptime_ms > 30000 &&
             !in.ringing && !in.banner_on && in.display_on) {
    armed_ = false;  // one question per battery session
    o.ask_low_batt = true;
  }
  return o;
}


}  // namespace app
