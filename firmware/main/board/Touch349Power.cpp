#ifdef BOARD_TOUCH349

// The 3.49 bar's screen off/on and what the power manager (app/power.h) asks of the board.
// - Screen off/on (PWR tap, HTTP /display, a touch on the dark screen, the alarm): the picture collapses, the backlight
//   PWM goes dark, then the backlight boost converter is switched off (BL_EN); back on in reverse.
//   The panel itself is not put to sleep: the AXS15231B scans touch together with the display, and on the board
//   (2026-12-04, audit T3) both Sleep In and Display Off stopped its touch interrupt (taps for minutes, no expander
//   edge), Display Off after one stale report. A touch must wake the screen, and with the converter off the screen is
//   already fully dark (checked on the board).
// - The night light sleep, the low-battery cut-off and the power log are app::Power; it reaches the screen, the pages
//   and the input state through the app::PowerHost calls below.

#include "Touch349Board.h"
#include "../../src/hal/backlight.h"
#include "../../src/hal/board.h"
#include "../../src/hal/buttons.h"
#include "../../src/hal/expander.h"
#include "../../src/hal/rtc.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>
#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <string.h>
#include <algorithm>
#include <stdlib.h>
#include "../model_host.h"
#include "../../src/model/ui_model.h"
#include "../../src/app/lang/Lang.h"
#include "../../src/app/motion/Motion.h"
#include "../../src/app/settings/Settings.h"
#include "../../src/ui/runtime/runtime.h"

static int64_t msNow() { return esp_timer_get_time() / 1000; }

std::string Touch349Board::command(const std::string &name, const std::string &arg)
{
  if (name == "touch") return injectTouch(arg);
  if (name == "battsim") return power_.battsim(arg);
  return model::pages::command(name, arg);
}

// Off: the picture collapses, the light goes out, the backlight supply is switched off; the board keeps running (Wi-Fi,
// HTTP). On: the supply first, with the light dark, then the next render unfolds the current page and brings the light
// up to lightPct().
void Touch349Board::setDisplayOn(bool on)
{
  if (on == display_on_) {
    return;
  }
  if (on && power_.cutOffWaiting()) {
    // A cut-off waits for PWR to come up: closing the latch now would keep a flat battery running. Nothing lights
    // until the check has proven external power (cutOffSurvived), on battery the board goes off first.
    return;
  }
  level_until_ms_ = 0;
  if (on) {
    crt_frame_ = -1;  // a collapse still running stops where it is: the page comes back
    off_at_ms_ = 0;
    hal::expander::setPowerLatch(true);  // PWR hold may have opened it
    hal::backlight::power(true);
    display_on_ = true;
    ui::resume();
    unfold_next_ = true;
    state.dirty = true;
    last_input_ms_ = msNow();  // switched on (a press, HTTP /display, the alarm): a whole idle time before night sleep
    return;
  }
  const uint16_t *from = ui::frame();  // what the panel shows
  if (from && anim_ && !anim_src_) {
    anim_src_ = (uint16_t *)heap_caps_malloc((size_t)WIDTH * HEIGHT * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  }
  if (from && anim_ && anim_src_) {
    memcpy(anim_src_, from, (size_t)WIDTH * HEIGHT * sizeof(uint16_t));
    crt_frame_ = 0;
    crt_next_ms_ = msNow();
  } else {
    hal::backlight::fade(0, OFF_FADE_MS);
  }
  off_at_ms_ = msNow() + OFF_FADE_MS;  // after the collapse, when there is one (pumpTransition)
  display_on_ = false;
  ui::suspend();  // no LVGL work and no UI frames while dark; the transition's own frames go straight there
  pumpTransition(msNow());    // the first frame now
}

// Once a second from the main loop: app::Power logs what changed and sleeps for the night when it may. V2 only: the
// wake-up by touch needs the expander interrupt on GPIO8. Idle: nobody has touched the bar for settings::sleepAfterS().
void Touch349Board::sleepIfDue()
{
  int64_t now_ms = msNow();
  bool idle = hal::board::touchIrq() && hal::expander::present() && now_ms - last_input_ms_ >= settings::sleepAfterS() * 1000LL &&
              !touching_ && !buttons_.down();
  power_.tick(idle);
}

void Touch349Board::displayOffNow()
{
  setDisplayOn(false);
  finishDisplayOff();
}

void Touch349Board::notice(const char *title, const char *line) { showNotice(T(title), T(line)); }

NightInputs Touch349Board::nightInputs(const DateTime &t) { return pagesNightInputs(t); }

void Touch349Board::sensorsSleep(bool asleep) { Motion_Sleep(asleep); }

void Touch349Board::clockStale() { hal::rtc::stale(); }

void Touch349Board::wokeByHand()
{
  touching_ = true;
  swallow_touch_ = true;
  buttons_.rearmPwr(hal::buttons::pwr());
  if (hal::buttons::boot()) buttons_.bootUsed(msNow());
}

void Touch349Board::pwrUsed() { buttons_.rearmPwr(true); }

#endif  // BOARD_TOUCH349
