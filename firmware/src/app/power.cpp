// Power manager (app/power.h). Moved out of boards/touch349/Touch349Power.cpp in GUI refactor stage 4.

#include "power.h"

#include "../core/PowerLog.h"
#include "../core/Prefs.h"
#include "../core/Watchdog.h"
#include "../core/net.h"
#include "../core/state.h"
#include "../hal/buttons.h"
#include "../hal/expander.h"
#include "../hal/gpio_input.h"
#include "../hal/sleep.h"
#include "../hal/touch.h"
#include "../hal/usb.h"
#include "../hal/battery.h"
#include <algorithm>
#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>
#include <stdlib.h>

#define N_(en) en  // marks text for the translation tables (tools/check_i18n.py); the host translates it

namespace app {

Power &power()
{
  static Power p;
  return p;
}

// After the battery latch opens on battery, VSYS and the 3V3 rail collapse within milliseconds. Still running
// LatchReleaseCheck::EXTERNAL_MS after the release (PWR up) means VSYS is fed from USB (a charger the firmware cannot see).
// After that, no new cut-off attempt for this long (the charger is charging the cell).
#define CUTOFF_QUIET_MS (30 * 60 * 1000)
#define BATTSIM_MS (10 * 60 * 1000)
// Night sleep (V2, on battery unless the settings allow USB too): after settings::sleepAfterS() without a touch or a
// button the screen goes dark, Wi-Fi goes off and the chip sleeps in steps of NIGHT_STEP_S, checking between them
// whether the night, or the sleep, is over.
#define NIGHT_STEP_S 30

static int64_t msNow() { return esp_timer_get_time() / 1000; }

static uint16_t toMv(float v) { return v > 0 ? (uint16_t)lroundf(v * 1000) : 0; }

static uint8_t pctByte() { return state.batt_pct >= 0 ? (uint8_t)state.batt_pct : 255; }

void Power::begin(PowerHost *host)
{
  host_ = host;
  PowerLog_Begin();
  Prefs prefs;
  prefs.begin("rlcd", true);
  guard_.setAfterCut(prefs.getBool("lowcut", false));
  prefs.end();
  Adc_Update();
  uint16_t mv = toMv(Adc_LastSampleV());
  PowerLog_Add(PowerEvent::Boot, host_->now(), mv, 255, (uint8_t)esp_reset_reason(), guard_.afterCut());
  ESP_LOGI("power", "boot: reset %d, battery %u mV%s", (int)esp_reset_reason(), mv,
           guard_.afterCut() ? ", after a low-battery cut-off" : "");
}

void Power::batteryReading(float volts, bool rest)
{
  int64_t now_ms = msNow();
  uint16_t mv = toMv(volts);
  if (batt_sim_mv_ && now_ms < batt_sim_until_ms_) {
    mv = (uint16_t)batt_sim_mv_;
  } else {
    batt_sim_mv_ = 0;
  }
  if (now_ms < guard_quiet_until_ms_ || latch_check_.active()) return;  // no second cut-off while one waits
  bool external = hal::usb::hostConnected() || Adc_IsCharging();
  bool after_cut = guard_.afterCut();
  GuardAction a = guard_.feed((uint32_t)now_ms, mv, rest, external);
  if (after_cut && !guard_.afterCut()) {  // charged above the re-arm level: the next start is a normal one again
    Prefs prefs;
    prefs.begin("rlcd", false);
    prefs.putBool("lowcut", false);
    prefs.end();
  }
  if (a == GuardAction::Low) {
    ESP_LOGW("power", "battery %u mV under %u mV, confirming", mv, guard_.threshold(rest));
    PowerLog_Add(PowerEvent::BatteryLow, host_->now(), mv, pctByte(), rest, guard_.threshold(rest));
  } else if (a == GuardAction::CutOff) {
    cutOff(mv, guard_.threshold(rest));
  }
}

// Opens the battery latch. On battery the board is off a few ms later (PWR or USB starts it again); everything that
// must survive is written before. Still running afterwards = external power: latch closed again, logged, and no new
// attempt for a while. The wait for that answer is bounded (LatchReleaseCheck in BatteryGuard.h): PWR held past it
// leaves the latch open and the check running from the main loop (pollLatchCheck), so a stuck key neither blocks the
// loop nor closes the latch again; on battery the board then goes off as soon as PWR comes up.
void Power::cutOff(uint16_t mv, uint16_t thr)
{
  ESP_LOGW("power", "battery %u mV: cut-off", mv);
  PowerLog_Add(PowerEvent::CutOff, host_->now(), mv, pctByte(), 0, thr);
  Prefs prefs;
  prefs.begin("rlcd", false);
  prefs.putBool("lowcut", true);
  prefs.end();
  cut_was_on_ = host_->displayIsOn();
  cut_mv_ = mv;
  cut_thr_ = thr;
  if (cut_was_on_) {
    host_->notice(N_("BATTERY EMPTY"), N_("Charge it, then press PWR"));
    vTaskDelay(pdMS_TO_TICKS(3000));  // long enough to read the two lines
  }
  host_->displayOffNow();
  hal::usb::flush(50);
  hal::expander::setPowerLatch(false);
  latch_check_.start((uint32_t)msNow());
  while (!latch_check_.blockExpired((uint32_t)msNow())) {
    vTaskDelay(pdMS_TO_TICKS(50));
    Watchdog_Feed();
    if (latch_check_.feed((uint32_t)msNow(), hal::buttons::pwr())) {
      cutOffSurvived();
      return;
    }
  }
  ESP_LOGW("power", "PWR held after the cut-off: latch left open, off when PWR is let go unless on external power");
  PowerLog_Add(PowerEvent::CutOffHeld, host_->now(), mv, pctByte(), 0, thr);
  host_->pwrUsed();  // the press that is down now, and its release, are neither a tap nor a hold
}

// From the main loop while a cut-off waits for PWR to come up (cutOff above).
void Power::pollLatchCheck()
{
  if (latch_check_.active() && latch_check_.feed((uint32_t)msNow(), hal::buttons::pwr())) cutOffSurvived();
}

// The board ran on for LatchReleaseCheck::EXTERNAL_MS with the latch open and PWR up: external power.
void Power::cutOffSurvived()
{
  hal::expander::setPowerLatch(true);
  ESP_LOGW("power", "still running after the cut-off: external power");
  PowerLog_Add(PowerEvent::CutOffSkipped, host_->now(), cut_mv_, pctByte(), 1, cut_thr_);
  Prefs prefs;
  prefs.begin("rlcd", false);
  prefs.putBool("lowcut", false);
  prefs.end();
  guard_.setAfterCut(false);
  guard_.reset();
  guard_quiet_until_ms_ = msNow() + CUTOFF_QUIET_MS;
  if (cut_was_on_) host_->setDisplayOn(true);
}

std::string Power::battsim(const std::string &arg)
{
  // Test of the cut-off without running the battery down: the guard sees this voltage instead of the ADC's for
  // BATTSIM_MS (0 ends it). On battery a value under the threshold really switches the board off.
  int mv = atoi(arg.c_str());
  if (mv != 0 && (mv < 3000 || mv > 4500)) return "{\"error\":\"battsim: 3000..4500 mV, or 0\"}";
  batt_sim_mv_ = mv;
  batt_sim_until_ms_ = mv ? msNow() + BATTSIM_MS : 0;
  guard_quiet_until_ms_ = 0;
  ESP_LOGW("power", "battery simulation: %d mV", mv);
  return "{\"battsim\":" + std::to_string(mv) + "}";
}

// PWR held: dark screen, then the battery latch opens. On battery the board is off once PWR is let go; on USB it keeps
// running with the screen off and the next PWR tap wakes it.
void Power::powerOff()
{
  host_->displayOffNow();
  hal::expander::setPowerLatch(false);
}

// Once a second from the main loop: log what changed, then go to sleep if the night policy allows it and nobody has
// touched the bar for settings::sleepAfterS(). V2 only: the wake-up by touch needs the expander interrupt on GPIO8.
void Power::tick(bool idle)
{
  pollLatchCheck();
  if (latch_check_.active()) return;  // a cut-off waits for PWR to come up: no sleep, no logging in between
  int64_t now_ms = msNow();
  if (now_ms - power_tick_ms_ < 1000) return;
  power_tick_ms_ = now_ms;
  DateTime t = host_->now();
  NightInputs in = host_->nightInputs(t);
  in.usb_host = hal::usb::hostConnected();
  in.charging = Adc_IsCharging();  // the same source as the sleep loop's re-evaluation
  in.sleep_holdoff = now_ms < sleep_holdoff_until_ms_;
  bool clock_ok = in.year >= NIGHT_MIN_VALID_YEAR;
  bool night = in.has_window && clock_ok && nightInWindow(in.start_min, in.end_min, in.hour * 60 + in.minute);
  if (night != night_seen_) {
    if (night_seen_ >= 0) PowerLog_Add(night ? PowerEvent::NightStart : PowerEvent::NightEnd, t, toMv(state.batt_v), pctByte());
    night_seen_ = night;
    blocked_logged_ = SleepBlock::None;
  }
  if (state.charging != charge_seen_) {
    if (charge_seen_ >= 0) PowerLog_Add(state.charging ? PowerEvent::ChargeOn : PowerEvent::ChargeOff, t, toMv(state.batt_v), pctByte());
    charge_seen_ = state.charging;
  }

  if (!idle) return;
  SleepBlock why = nightSleepBlock(in);
  if (why == SleepBlock::None) {
    nightSleep(in);
    return;
  }
  // idle, and the night (or a clock that cannot tell) says sleep, but something refuses: once per reason
  bool loggable = why != SleepBlock::NotNight && why != SleepBlock::Disabled;
  if (loggable && why != blocked_logged_) {
    ESP_LOGI("sleep", "refused: %s", SLEEP_BLOCK_NAMES[(int)why]);
    PowerLog_Add(PowerEvent::Blocked, t, toMv(state.batt_v), pctByte(), (uint8_t)why);
    blocked_logged_ = why;
  }
}

// Light sleep until a hand, the clock or the battery ends it. A touch (through the expander), PWR or BOOT pulls its line
// low and wakes the chip; the timer ends each step at the next clock event (NightPolicy.h). Then the screen comes back
// and Wi-Fi reconnects. A touch or press that woke it is swallowed like one on the dark screen.
// Failures: the buttons' wake-up sources must be in place, else the board does not sleep at all (nobody could wake it by
// hand). A step whose timer cannot be armed is not slept (the policy would not be asked again until a hand came). A
// refused or failed esp_light_sleep_start() is looked at like a wake-up (a line that went low refuses the entry), then
// paused and retried with a bound (SleepEntryFailures); past it the sleep ends, and sleepIfDue() holds off for a while.
// Every exit, a failed one included, goes through the same restore below.
void Power::nightSleep(NightInputs in)
{
  ESP_LOGI("sleep", "night sleep");
  PowerLog_Add(PowerEvent::SleepEnter, host_->now(), toMv(state.batt_v), pctByte());
  hal::usb::flush(50);  // the line out before USB goes quiet
  host_->displayOffNow();
  host_->sensorsSleep(true);
  Net_Sleep(true);
  Adc_LoadStep();  // screen and Wi-Fi off: the cell relaxes upwards for minutes, which is no charger (hal/charge_trend.h)

  const int64_t t0 = msNow();
  uint16_t timer_steps = 0, strays = 0;
  WakeCause cause = WakeCause::None;
  SleepBlock ended = SleepBlock::None;
  SleepEntryFailures fails;
  esp_err_t err = hal::sleep::begin();
  if (err != ESP_OK) {
    ESP_LOGE("sleep", "button wake-up not set up (%s): no night sleep", esp_err_to_name(err));
    PowerLog_Add(PowerEvent::SleepFailed, host_->now(), toMv(state.batt_v), pctByte(), 1, (uint16_t)err, 0, 1, 0);
    cause = WakeCause::SleepError;
  }
  while (cause == WakeCause::None) {
    // The expander mutex is held from reading its input port (which releases its INT line) until the chip is awake
    // again, so no other task's expander access (the radio's amplifier bit) can latch a new interrupt in between.
    hal::expander::lock();
    bool int_ok = hal::expander::clearIrqLocked() && !hal::gpio_input::low(hal::expander::V2_INT_PIN);
    if (hal::buttons::pwr() || hal::buttons::boot()) {
      hal::expander::unlock();
      cause = hal::buttons::pwr() ? WakeCause::PwrKey : WakeCause::BootKey;
      break;
    }
    // A line that stays low (a failed read, an input that keeps it asserted) would end every step at once: a busy loop.
    // It is left out of the wake sources for this step; the buttons and the timer still wake the chip.
    if (!hal::sleep::armExpander(int_ok)) strays++;
    int stage;
    err = hal::sleep::step(nightSecondsToEvent(in, NIGHT_STEP_S), stage);
    hal::expander::unlock();
    Watchdog_Feed();
    bool slept = err == ESP_OK;
    if (slept) fails.onSlept();
    // A wake-up by GPIO, or an entry that was refused (a wake-up line already low refuses it): who was it?
    if (!slept || hal::sleep::wokeByLine()) {
      int x, y;
      if (hal::buttons::pwr()) {
        cause = WakeCause::PwrKey;
        break;
      }
      if (hal::buttons::boot()) {
        cause = WakeCause::BootKey;
        break;
      }
      if (hal::touch::read(x, y)) {
        cause = WakeCause::Touch;
        break;
      }
      if (slept) strays++;  // another expander input (the RTC, the IMU): look again like after the timer
    } else {
      timer_steps++;
    }
    if (!slept) {
      uint32_t pause_ms;
      bool retry = fails.onFailure(err == ESP_ERR_NOT_ALLOWED, pause_ms);
      ESP_LOGW("sleep", "%s failed: %s (%d in a row)%s", stage == 3 ? "timer wake-up" : "light sleep entry",
               esp_err_to_name(err), fails.run(), retry ? "" : ", giving up");
      PowerLog_Add(PowerEvent::SleepFailed, host_->now(), toMv(Adc_LastSampleV()), pctByte(), (uint8_t)stage, (uint16_t)err,
                   (uint16_t)fails.total(), retry ? 0 : 1, (uint8_t)fails.run());
      if (!retry) {
        cause = WakeCause::SleepError;
        break;
      }
      vTaskDelay(pdMS_TO_TICKS(pause_ms));  // awake but idle: a cause that persists costs pauses, never a busy loop
      Watchdog_Feed();
    }
    // Whatever woke it: the clock (and a DST change), the battery, the USB host, the charger. The USB host flag is
    // updated by a FreeRTOS tick hook (SOF seen per tick), so give it two ticks after the wake-up first.
    vTaskDelay(2);
    Net_ZoneCheck();
    host_->clockStale();
    DateTime t = host_->now();
    Adc_Update();
    batteryReading(Adc_LastSampleV(), true);  // on battery a cut-off ends here, the board is off
    if (latch_check_.active()) {  // a cut-off waits for PWR to come up (PWR held): stay awake and dark until then
      cause = WakeCause::Battery;
      break;
    }
    in = host_->nightInputs(t);
    in.usb_host = hal::usb::hostConnected();
    in.charging = Adc_IsCharging();
    ended = nightSleepBlock(in);
    if (ended != SleepBlock::None) {
      cause = WakeCause::Policy;
      break;
    }
  }

  // Restore, on every exit. A failure here cannot be undone by retrying, but it must be seen in the log.
  hal::sleep::end();
  Net_Sleep(false);
  host_->sensorsSleep(false);
  host_->clockStale();
  if (cause == WakeCause::SleepError) sleep_holdoff_until_ms_ = msNow() + NIGHT_SLEEP_HOLDOFF_S * 1000LL;
  int64_t slept_s = (msNow() - t0) / 1000;
  PowerLog_Add(PowerEvent::SleepExit, host_->now(), toMv(Adc_LastSampleV()), pctByte(), (uint8_t)cause,
               (uint16_t)std::min<int64_t>(slept_s, 65535), timer_steps, strays, (uint8_t)ended);
  bool by_hand = cause == WakeCause::Touch || cause == WakeCause::PwrKey || cause == WakeCause::BootKey;
  if (by_hand) host_->wokeByHand();  // the touch or press that woke it does nothing else
  blocked_logged_ = SleepBlock::None;
  host_->setDisplayOn(true);  // refused while a cut-off waits for PWR (WakeCause::Battery)
  const char *why = by_hand ? "hand" : cause == WakeCause::SleepError ? "sleep failed"
                    : cause == WakeCause::Battery ? "cut-off" : SLEEP_BLOCK_NAMES[(int)ended];
  ESP_LOGI("sleep", "awake after %d s (%s), %u timer steps, %u stray wake-ups, %d failed entries", (int)slept_s, why,
           timer_steps, strays, fails.total());
}

}  // namespace app
