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

#ifdef BOARD_TOUCH349

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_timer.h>
#include "power.h"
#include "../core/Prefs.h"
#include "../hal/backlight.h"
#include "../hal/battery.h"
#include "../hal/board.h"
#include "../hal/expander.h"

namespace app::display {

namespace {

Host host = {};
DisplayPolicy light_;  // saved brightness, temporary dimming, BOOT steps
bool on_ = true;
bool unfold_next = true;      // the next picture comes in with the power-on transition (also at boot)
int64_t level_until_ms = 0;   // the brightness overlay is on screen until then
int64_t off_at_ms = 0;        // the light has faded out by then: the backlight supply goes off

int64_t msNow() { return esp_timer_get_time() / 1000; }

void pump(int64_t now_ms)
{
  if (host.collapse_pump(now_ms)) {
    hal::backlight::fade(0, OFF_FADE_MS);
    off_at_ms = now_ms + OFF_FADE_MS;
  }
  if (off_at_ms && !host.collapsing() && now_ms >= off_at_ms) {
    off_at_ms = 0;
    hal::backlight::set(0);
    hal::backlight::power(false);
    Adc_LoadStep();  // the backlight's current is gone: the rise that follows is no charger
  }
}

}  // namespace

void begin(const Host &h)
{
  host = h;
  hal::backlight::begin(hal::board::v2());
  Prefs prefs;
  prefs.begin("rlcd", true);
  light_.setBrightness(prefs.getUChar("bright", light_.brightness()));
  prefs.end();
}

bool on() { return on_; }

void setOn(bool on)
{
  if (on == on_) {
    return;
  }
  if (on && power().cutOffWaiting()) {
    // A cut-off waits for PWR to come up: closing the latch now would keep a flat battery running. Nothing lights
    // until the check has proven external power (cutOffSurvived), on battery the board goes off first.
    return;
  }
  level_until_ms = 0;
  if (on) {
    host.collapse_stop();  // a collapse still running stops where it is: the page comes back
    off_at_ms = 0;
    hal::expander::setPowerLatch(true);  // PWR hold may have opened it
    hal::backlight::power(true);
    on_ = true;
    host.resume();
    unfold_next = true;
    host.redraw();
    // switched on (a press, HTTP /display, the alarm): a whole idle time before night sleep
    power().noteInput(msNow());
    return;
  }
  if (!host.collapse_begin(msNow())) {
    hal::backlight::fade(0, OFF_FADE_MS);
  }
  off_at_ms = msNow() + OFF_FADE_MS;  // after the collapse, when there is one (pump)
  on_ = false;
  host.suspend();  // no LVGL work and no UI frames while dark; the transition's own frames go straight there
  pump(msNow());   // the first frame now
}

void offNow()
{
  setOn(false);
  while (host.collapsing() || off_at_ms) {
    int64_t now_ms = msNow();
    int64_t due = host.collapsing() ? host.collapse_due() : off_at_ms;
    if (due > now_ms) vTaskDelay(pdMS_TO_TICKS((uint32_t)(due - now_ms)) + 1);
    pump(msNow());
  }
}

void tick(int64_t now_ms)
{
  pump(now_ms);
  if (level_until_ms && now_ms - level_until_ms > 0) {
    level_until_ms = 0;
    host.redraw();  // overlay gone: redraw what is under it
  }
}

uint32_t waitMs(int64_t now_ms, uint32_t wait)
{
  if (level_until_ms) {
    int64_t left = level_until_ms - now_ms;
    wait = std::min(wait, left > 0 ? (uint32_t)std::min<int64_t>(left, wait) : 0u);
  }
  if (host.collapsing() || off_at_ms) {  // the screen-off transition's next step
    int64_t left = (host.collapsing() ? host.collapse_due() : off_at_ms) - now_ms;
    wait = std::min(wait, left > 0 ? (uint32_t)std::min<int64_t>(left, wait) : 0u);
  }
  return wait;
}

void setBrightness(int pct, bool show_level)
{
  light_.setBrightness(pct);  // a hand on the brightness wins over night mode / low-battery dimming
  if (on_) {
    if (show_level) {
      level_until_ms = msNow() + LEVEL_SHOW_MS;
      host.render_now();
    }
    hal::backlight::fade(light_.applied(), 90);
  }
  Prefs prefs;
  prefs.begin("rlcd", false);
  prefs.putUChar("bright", light_.brightness());
  prefs.end();
}

int brightness() { return light_.brightness(); }

void setDim(int pct)
{
  light_.setDim(pct);
  if (on_) hal::backlight::fade(light_.applied(), 400);
}

int dim() { return light_.dim(); }

// One step along LEVELS from the nearest one; at either end the direction turns, so a dark room never jumps straight to
// full light.
void step()
{
  DisplayPolicy next = light_;
  setBrightness(next.step());
  light_ = next;  // keeps the direction the step chose (setBrightness set the same level)
}

int level() { return level_until_ms ? light_.brightness() : -1; }

bool takeUnfold()
{
  bool u = unfold_next;
  unfold_next = false;
  return u;
}

void light(uint32_t ms)
{
  if (ms) hal::backlight::fade(light_.applied(), ms);
  else hal::backlight::set(light_.applied());
}

}  // namespace app::display

#endif
