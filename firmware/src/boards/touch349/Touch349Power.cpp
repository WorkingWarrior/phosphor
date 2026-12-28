#ifdef BOARD_TOUCH349

// Power manager of the 3.49 bar: every change of the power state goes through here.
// - Screen off/on (PWR tap, HTTP /display, a touch on the dark screen, the alarm): the picture collapses, the backlight
//   PWM goes dark, then the backlight boost converter is switched off (BL_EN); back on in reverse.
//   The panel itself is not put to sleep: the AXS15231B scans touch together with the display, and on the board
//   (2026-12-04, audit T3) both Sleep In and Display Off stopped its touch interrupt (taps for minutes, no expander
//   edge), Display Off after one stale report. A touch must wake the screen, and with the converter off the screen is
//   already fully dark (checked on the board).
// - Night light sleep: decided by NightPolicy.h from the gadget's state (Gadget_NightInputs) plus USB and charging;
//   the chip sleeps in steps that end at the next clock event, and after every wake-up, whatever caused it, the
//   decision is made again (clock, battery, USB host, charger).
// - Low-battery cut-off: BatteryGuard.h decides, cutOff() releases the battery latch.
// - Power log (core/PowerLog.h): boot, sleep in and out, refusals, charging, night start and end, cut-off.
// Touch349Board.cpp keeps the drivers (panel, touch, expander, buttons); it calls in here for the transitions.

#include "Touch349Board.h"
#include "Touch349Pins.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>
#include <esp_log.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <string.h>
#include <driver/gpio.h>
#include <driver/ledc.h>
#include <driver/usb_serial_jtag.h>
#include <algorithm>
#include <stdlib.h>
#include "gadget/Gadget.h"
#include "gadget/Lang.h"
#include "gadget/Motion.h"
#include "gadget/Settings.h"
#include "../../core/net.h"
#include "../../core/Prefs.h"
#include "../../core/PowerLog.h"
#include "../../core/Watchdog.h"
#include "../../hw/adc_bsp.h"
#include "../../hal/touch.h"
#include "../../ui/runtime/runtime.h"

// After the battery latch opens on battery, VSYS and the 3V3 rail collapse within milliseconds. Still running
// LatchReleaseCheck::EXTERNAL_MS after the release (PWR up) means VSYS is fed from USB (a charger the firmware cannot see).
// After that, no new cut-off attempt for this long (the charger is charging the cell).
#define CUTOFF_QUIET_MS (30 * 60 * 1000)
#define BATTSIM_MS (10 * 60 * 1000)

static int64_t msNow() { return esp_timer_get_time() / 1000; }

static uint16_t toMv(float v) { return v > 0 ? (uint16_t)lroundf(v * 1000) : 0; }

static uint8_t pctByte() { return state.batt_pct >= 0 ? (uint8_t)state.batt_pct : 255; }

void Touch349Board::powerBegin()
{
  PowerLog_Begin();
  Prefs prefs;
  prefs.begin("rlcd", true);
  guard_.setAfterCut(prefs.getBool("lowcut", false));
  prefs.end();
  Adc_Update();
  uint16_t mv = toMv(Adc_LastSampleV());
  PowerLog_Add(PowerEvent::Boot, now(), mv, 255, (uint8_t)esp_reset_reason(), guard_.afterCut());
  ESP_LOGI("power", "boot: reset %d, battery %u mV%s", (int)esp_reset_reason(), mv,
           guard_.afterCut() ? ", after a low-battery cut-off" : "");
}

void Touch349Board::batteryReading(float volts, bool rest)
{
  int64_t now_ms = msNow();
  uint16_t mv = toMv(volts);
  if (batt_sim_mv_ && now_ms < batt_sim_until_ms_) {
    mv = (uint16_t)batt_sim_mv_;
  } else {
    batt_sim_mv_ = 0;
  }
  if (now_ms < guard_quiet_until_ms_ || latch_check_.active()) return;  // no second cut-off while one waits
  bool external = usb_serial_jtag_is_connected() || Adc_IsCharging();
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
    PowerLog_Add(PowerEvent::BatteryLow, now(), mv, pctByte(), rest, guard_.threshold(rest));
  } else if (a == GuardAction::CutOff) {
    cutOff(mv, guard_.threshold(rest));
  }
}

// Opens the battery latch. On battery the board is off a few ms later (PWR or USB starts it again); everything that
// must survive is written before. Still running afterwards = external power: latch closed again, logged, and no new
// attempt for a while. The wait for that answer is bounded (LatchReleaseCheck in BatteryGuard.h): PWR held past it
// leaves the latch open and the check running from the main loop (pollLatchCheck), so a stuck key neither blocks the
// loop nor closes the latch again; on battery the board then goes off as soon as PWR comes up.
void Touch349Board::cutOff(uint16_t mv, uint16_t thr)
{
  ESP_LOGW("power", "battery %u mV: cut-off", mv);
  PowerLog_Add(PowerEvent::CutOff, now(), mv, pctByte(), 0, thr);
  Prefs prefs;
  prefs.begin("rlcd", false);
  prefs.putBool("lowcut", true);
  prefs.end();
  cut_was_on_ = display_on_;
  cut_mv_ = mv;
  cut_thr_ = thr;
  if (cut_was_on_) {
    showNotice(T("BATTERY EMPTY"), T("Charge it, then press PWR"));
    vTaskDelay(pdMS_TO_TICKS(3000));  // long enough to read the two lines
  }
  setDisplayOn(false);
  finishDisplayOff();
  usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(50));
  setPowerLatch(false);
  latch_check_.start((uint32_t)msNow());
  while (!latch_check_.blockExpired((uint32_t)msNow())) {
    vTaskDelay(pdMS_TO_TICKS(50));
    Watchdog_Feed();
    if (latch_check_.feed((uint32_t)msNow(), pinLow(PWR_PIN))) {
      cutOffSurvived();
      return;
    }
  }
  ESP_LOGW("power", "PWR held after the cut-off: latch left open, off when PWR is let go unless on external power");
  PowerLog_Add(PowerEvent::CutOffHeld, now(), mv, pctByte(), 0, thr);
  pwr_armed_ = false;  // the press that is down now, and its release, are neither a tap nor a hold
  pwr_down_ms_ = 0;
  pwr_held_ = false;
}

// From the main loop while a cut-off waits for PWR to come up (cutOff above).
void Touch349Board::pollLatchCheck()
{
  if (latch_check_.active() && latch_check_.feed((uint32_t)msNow(), pinLow(PWR_PIN))) cutOffSurvived();
}

// The board ran on for LatchReleaseCheck::EXTERNAL_MS with the latch open and PWR up: external power.
void Touch349Board::cutOffSurvived()
{
  setPowerLatch(true);
  ESP_LOGW("power", "still running after the cut-off: external power");
  PowerLog_Add(PowerEvent::CutOffSkipped, now(), cut_mv_, pctByte(), 1, cut_thr_);
  Prefs prefs;
  prefs.begin("rlcd", false);
  prefs.putBool("lowcut", false);
  prefs.end();
  guard_.setAfterCut(false);
  guard_.reset();
  guard_quiet_until_ms_ = msNow() + CUTOFF_QUIET_MS;
  if (cut_was_on_) setDisplayOn(true);
}

std::string Touch349Board::command(const std::string &name, const std::string &arg)
{
  if (name == "touch") return injectTouch(arg);
  if (name != "battsim") return Gadget_Command(name, arg);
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

// BL_EN (TCA9554 EXIO1) switches the AP3032 boost converter that feeds the LEDs. Off, nothing lights whatever GPIO42
// does; GPIO42 is then left low (no current from it through R52/R49 into the converter's FB node, ~65 uA when high),
// and light sleep isolates it anyway. On: GPIO42 back to "dark" first, then BL_EN, and the fade brings the light up.
void Touch349Board::backlightPower(bool on)
{
  if (!v2_) return;
  if (on) {
    setDuty(0);  // dark (active low), output enabled again
    setExpanderBit(TCA_EXIO_V2_BL_EN, true);
  } else {
    setExpanderBit(TCA_EXIO_V2_BL_EN, false);
    ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0);
  }
}

// Off: the picture collapses, the light goes out, the backlight supply is switched off; the board keeps running (Wi-Fi,
// HTTP). On: the supply first, with the light dark, then the next render unfolds the current page and brings the light
// up to lightPct().
void Touch349Board::setDisplayOn(bool on)
{
  if (on == display_on_) {
    return;
  }
  if (on && latch_check_.active()) {
    // A cut-off waits for PWR to come up: closing the latch now would keep a flat battery running. Nothing lights
    // until the check has proven external power (cutOffSurvived), on battery the board goes off first.
    return;
  }
  level_until_ms_ = 0;
  if (on) {
    crt_frame_ = -1;  // a collapse still running stops where it is: the page comes back
    off_at_ms_ = 0;
    setPowerLatch(true);  // PWR hold may have opened it
    backlightPower(true);
    display_on_ = true;
    ui::setPanelActive(true);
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
    fadeBacklight(lightPct(), 0, OFF_FADE_MS);
  }
  off_at_ms_ = msNow() + OFF_FADE_MS;  // after the collapse, when there is one (pumpTransition)
  display_on_ = false;
  ui::setPanelActive(false);  // the UI's frames stop reaching the panel; the transition's own frames go straight there
  pumpTransition(msNow());    // the first frame now
}

// PWR held: dark screen, then the battery latch opens. On battery the board is off once PWR is let go; on USB it keeps
// running with the screen off and the next PWR tap wakes it.
void Touch349Board::powerOff()
{
  setDisplayOn(false);
  finishDisplayOff();
  setPowerLatch(false);
}

bool Touch349Board::clearExpanderIrqLocked()
{
  uint8_t in;
  return i2c_.i2c_read_buff(expander_, TCA_REG_INPUT, &in, 1) == ESP_OK;
}

// Once a second from the main loop: log what changed, then go to sleep if the night policy allows it and nobody has
// touched the bar for settings::sleepAfterS(). V2 only: the wake-up by touch needs the expander interrupt on GPIO8.
void Touch349Board::sleepIfDue()
{
  pollLatchCheck();
  if (latch_check_.active()) return;  // a cut-off waits for PWR to come up: no sleep, no logging in between
  int64_t now_ms = msNow();
  if (now_ms - power_tick_ms_ < 1000) return;
  power_tick_ms_ = now_ms;
  DateTime t = now();
  NightInputs in = Gadget_NightInputs(t);
  in.usb_host = usb_serial_jtag_is_connected();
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

  if (!touch_irq_ || !expander_) return;
  if (now_ms - last_input_ms_ < settings::sleepAfterS() * 1000LL || touching_ || pwr_down_ms_ || boot_down_ms_) return;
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
void Touch349Board::nightSleep(NightInputs in)
{
  ESP_LOGI("sleep", "night sleep");
  PowerLog_Add(PowerEvent::SleepEnter, now(), toMv(state.batt_v), pctByte());
  usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(50));  // the line out before USB goes quiet
  setDisplayOn(false);
  finishDisplayOff();
  Motion_Sleep(true);
  Net_Sleep(true);
  Adc_LoadStep();  // screen and Wi-Fi off: the cell relaxes upwards for minutes, which is no charger (ChargeTrend.h)
  const gpio_num_t INT = (gpio_num_t)V2_EXIO_INT_PIN;
  const gpio_num_t pins[] = { INT, (gpio_num_t)BOOT_PIN, (gpio_num_t)PWR_PIN };
  for (gpio_num_t p : pins) gpio_intr_disable(p);

  const int64_t t0 = msNow();
  uint16_t timer_steps = 0, strays = 0;
  WakeCause cause = WakeCause::None;
  SleepBlock ended = SleepBlock::None;
  SleepEntryFailures fails;
  esp_err_t err = gpio_wakeup_enable((gpio_num_t)BOOT_PIN, GPIO_INTR_LOW_LEVEL);
  if (err == ESP_OK) err = gpio_wakeup_enable((gpio_num_t)PWR_PIN, GPIO_INTR_LOW_LEVEL);
  if (err == ESP_OK) err = esp_sleep_enable_gpio_wakeup();
  if (err != ESP_OK) {
    ESP_LOGE("sleep", "button wake-up not set up (%s): no night sleep", esp_err_to_name(err));
    PowerLog_Add(PowerEvent::SleepFailed, now(), toMv(state.batt_v), pctByte(), 1, (uint16_t)err, 0, 1, 0);
    cause = WakeCause::SleepError;
  }
  while (cause == WakeCause::None) {
    // The expander mutex is held from reading its input port (which releases its INT line) until the chip is awake
    // again, so no other task's expander access (the radio's amplifier bit) can latch a new interrupt in between.
    xSemaphoreTake(expander_mx_, portMAX_DELAY);
    bool int_ok = clearExpanderIrqLocked() && !pinLow(V2_EXIO_INT_PIN);
    if (pinLow(PWR_PIN) || pinLow(BOOT_PIN)) {
      xSemaphoreGive(expander_mx_);
      cause = pinLow(PWR_PIN) ? WakeCause::PwrKey : WakeCause::BootKey;
      break;
    }
    // A line that stays low (a failed read, an input that keeps it asserted) would end every step at once: a busy loop.
    // It is left out of the wake sources for this step; the buttons and the timer still wake the chip.
    if (!int_ok || gpio_wakeup_enable(INT, GPIO_INTR_LOW_LEVEL) != ESP_OK) {
      gpio_wakeup_disable(INT);
      strays++;
    }
    int stage = 3;
    err = esp_sleep_enable_timer_wakeup((uint64_t)nightSecondsToEvent(in, NIGHT_STEP_S) * 1000000ULL);
    if (err == ESP_OK) {
      stage = 2;
      err = esp_light_sleep_start();
    }
    xSemaphoreGive(expander_mx_);
    Watchdog_Feed();
    bool slept = err == ESP_OK;
    if (slept) fails.onSlept();
    // A wake-up by GPIO, or an entry that was refused (a wake-up line already low refuses it): who was it?
    if (!slept || (esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_GPIO))) {
      int x, y;
      if (pinLow(PWR_PIN)) {
        cause = WakeCause::PwrKey;
        break;
      }
      if (pinLow(BOOT_PIN)) {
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
      PowerLog_Add(PowerEvent::SleepFailed, now(), toMv(Adc_LastSampleV()), pctByte(), (uint8_t)stage, (uint16_t)err,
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
    rtc_valid_ = false;
    DateTime t = now();
    Adc_Update();
    batteryReading(Adc_LastSampleV(), true);  // on battery a cut-off ends here, the board is off
    if (latch_check_.active()) {  // a cut-off waits for PWR to come up (PWR held): stay awake and dark until then
      cause = WakeCause::Battery;
      break;
    }
    in = Gadget_NightInputs(t);
    in.usb_host = usb_serial_jtag_is_connected();
    in.charging = Adc_IsCharging();
    ended = nightSleepBlock(in);
    if (ended != SleepBlock::None) {
      cause = WakeCause::Policy;
      break;
    }
  }

  // Restore, on every exit. A failure here cannot be undone by retrying, but it must be seen in the log.
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);  // ESP_ERR_INVALID_STATE when none was set: expected
  for (gpio_num_t p : pins) gpio_wakeup_disable(p);
  ESP_ERROR_CHECK_WITHOUT_ABORT(gpio_set_intr_type(INT, GPIO_INTR_NEGEDGE));
  ESP_ERROR_CHECK_WITHOUT_ABORT(gpio_set_intr_type((gpio_num_t)BOOT_PIN, GPIO_INTR_ANYEDGE));
  ESP_ERROR_CHECK_WITHOUT_ABORT(gpio_set_intr_type((gpio_num_t)PWR_PIN, GPIO_INTR_ANYEDGE));
  for (gpio_num_t p : pins) ESP_ERROR_CHECK_WITHOUT_ABORT(gpio_intr_enable(p));
  Net_Sleep(false);
  Motion_Sleep(false);
  rtc_valid_ = false;
  if (cause == WakeCause::SleepError) sleep_holdoff_until_ms_ = msNow() + NIGHT_SLEEP_HOLDOFF_S * 1000LL;
  int64_t slept_s = (msNow() - t0) / 1000;
  PowerLog_Add(PowerEvent::SleepExit, now(), toMv(Adc_LastSampleV()), pctByte(), (uint8_t)cause,
               (uint16_t)std::min<int64_t>(slept_s, 65535), timer_steps, strays, (uint8_t)ended);
  bool by_hand = cause == WakeCause::Touch || cause == WakeCause::PwrKey || cause == WakeCause::BootKey;
  if (by_hand) {  // the touch or press that woke it does nothing else
    touching_ = true;
    swallow_touch_ = true;
    pwr_armed_ = !pinLow(PWR_PIN);
    if (pinLow(BOOT_PIN)) {
      boot_down_ms_ = msNow();
      boot_held_ = true;
    }
  }
  blocked_logged_ = SleepBlock::None;
  setDisplayOn(true);  // refused while a cut-off waits for PWR (WakeCause::Battery)
  const char *why = by_hand ? "hand" : cause == WakeCause::SleepError ? "sleep failed"
                    : cause == WakeCause::Battery ? "cut-off" : SLEEP_BLOCK_NAMES[(int)ended];
  ESP_LOGI("sleep", "awake after %d s (%s), %u timer steps, %u stray wake-ups, %d failed entries", (int)slept_s, why,
           timer_steps, strays, fails.total());
}

#endif  // BOARD_TOUCH349
