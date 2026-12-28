#ifdef BOARD_TOUCH349

// Hardware side of the Waveshare ESP32-S3-Touch-LCD-3.49: pins, panel, touch, clock, battery. Pages are in Touch349Ui.cpp.
// Pin map and panel setup follow Waveshare's Arduino examples (Examples/Arduino/09_LVGL_V8_Test).

#include "Touch349Board.h"
#include "../../ui/screens/screens.h"
#include "../../hal/backlight.h"
#include "../../hal/buttons.h"
#include "../../hal/expander.h"
#include "../../hal/gpio_input.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <algorithm>
#include <esp_timer.h>
#include "gadget/Apps.h"
#include "gadget/Gadget.h"
#include "gadget/Settings.h"
#include "gadget/Radio.h"
#include "gadget/Motion.h"
#include "../../core/Prefs.h"
#include <esp_log.h>
#include <driver/usb_serial_jtag.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <driver/ledc.h>
#include "../../core/Diag.h"
#include "../../hal/display.h"
#include "../../hal/touch.h"
#include "../../ui/runtime/runtime.h"
#include "../../ui/fx/crt_transition.h"
#include "../../core/net.h"
#include "../../core/Watchdog.h"
#include "../../hw/adc_bsp.h"
#include "../../hw/i2c_equipment.h"

#define I2C_SCL_PIN 48
#define I2C_SDA_PIN 47
#define TOUCH_SCL_PIN 18
#define TOUCH_SDA_PIN 17

#define RTC_ADDR 0x51
#define TCA9554_ADDR 0x20

#define TOUCH_POLL_MS 30
// The main loop sleeps at most this long with nothing to poll.
#define LOOP_IDLE_MS 50

#define LEVEL_SHOW_MS 1500

Touch349Board::Touch349Board()
  : i2c_(I2C_SCL_PIN, I2C_SDA_PIN, 0),
    touch_i2c_(TOUCH_SCL_PIN, TOUCH_SDA_PIN, 1)
{
}

// Edges on the expander interrupt line (V2): touch (hal/touch.h) and the IMU's wake-up interrupt share it.
static void IRAM_ATTR exioIsr(void *)
{
  hal::touch::edgeFromIsr();
  Motion_ExpanderEdge();
  Board_WakeLoopFromIsr();
}

void Touch349Board::begin()
{
  hal::buttons::begin(Board_WakeLoopFromIsr);  // either key changed: the loop reads them (checkButtons)
  buttons_.rearmPwr(hal::buttons::pwr());
  hal::expander::begin(&i2c_);
  Rtc_Setup(&i2c_, RTC_ADDR);
  Adc_PortInit();
  hal::touch::begin(touch_i2c_.Get_I2cBusHandle());

  canvas_ = (uint16_t *)heap_caps_calloc((size_t)WIDTH * HEIGHT, sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  anim_ = (uint16_t *)heap_caps_malloc((size_t)WIDTH * HEIGHT * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!canvas_ || !anim_) {
    ESP_LOGE("touch349", "out of memory for canvas");
    return;
  }
  initPanel();
  hal::backlight::begin(v2_);
  Prefs prefs;
  prefs.begin("rlcd", true);
  light_.setBrightness(prefs.getUChar("bright", light_.brightness()));
  prefs.end();
  power_.begin(this);
  Gadget_Begin(canvas_, &i2c_, [](bool on) { hal::expander::setAmp(on); });
  if (touch_irq_) Motion_UseWakeInterrupt();
}

// The panel (hal/display.h) and the LVGL runtime over it; the revision the panel tells, and what V2 moved onto the
// expander: the backlight enable and the touch interrupt.
void Touch349Board::initPanel()
{
  hal::display::Revision rev;
  ESP_ERROR_CHECK(hal::display::begin(rev));
  v2_ = rev.v2;
  snprintf(rev_info_, sizeof(rev_info_), "%s te=%d", v2_ ? "v2" : "v1", rev.te_edges);
  ESP_LOGI("touch349", "board %s", rev_info_);
  static Touch349Board *self = this;
  ui::Hooks hooks = {};
  hooks.down = [](int x, int y, int64_t ms) { self->touchDown(x, y, ms); };
  hooks.move = [](int x, int y, int64_t ms) { self->touchMove(x, y, ms); };
  hooks.up = [](int, int, int64_t) { self->touchUp(); };
  hooks.pushed = [](uint32_t us, bool ok) {
    if (ok) diag::framePushed(us);
    else diag::flushTimeout(us);
  };
  hooks.composed = [](uint32_t us) {  // a scene drawing itself in the refresh is content (render), not compose
    uint32_t scene = Gadget_TakeSceneUs();
    diag::frameComposed(us > scene ? us - scene : 0);
  };
  diag::setUiHeapSource([] {
    ui::HeapUse h = ui::heapUse();
    return diag::UiHeap{ h.used, h.peak, h.blocks };
  });
  if (!ui::init(hooks)) {
    // ui::init released what it had made and runs Degraded: pictures straight to the panel, touch without LVGL.
    ESP_LOGE("touch349", "UI runtime unavailable (out of memory): running without LVGL");
  }
  if (v2_) {
    // Reset is on the expander there and not needed; the backlight enable is too.
    hal::expander::setOutput(hal::expander::EXIO_V2_BL_EN, true);
    hal::gpio_input::pullup(hal::expander::V2_INT_PIN, GPIO_INTR_NEGEDGE, exioIsr);
    touch_irq_ = true;
    if (hal::expander::present()) {
      hal::touch::useIrq(hal::expander::V2_INT_PIN, hal::expander::clearIrq);
      hal::expander::makeOutput(hal::expander::EXIO_V2_BL_EN);
    } else {
      hal::touch::useIrq(hal::expander::V2_INT_PIN, nullptr);
    }
  }
}

// Shows the level overlay at once (unless the caller shows the level itself), then the light glides to the new level.
// With the screen off it only stores it.
void Touch349Board::setBrightness(int pct, bool show_level)
{
  light_.setBrightness(pct);  // a hand on the brightness wins over night mode / low-battery dimming
  if (display_on_) {
    if (show_level) {
      level_until_ms_ = (esp_timer_get_time() / 1000) + LEVEL_SHOW_MS;
      render(now());
    }
    hal::backlight::fade(lightPct(), 90);
  }
  Prefs prefs;
  prefs.begin("rlcd", false);
  prefs.putUChar("bright", light_.brightness());
  prefs.end();
}

// Dims (or ends the dimming) without saving: night mode and the low-battery prompt. Never below the panel's minimum.
void Touch349Board::setDim(int pct)
{
  light_.setDim(pct);
  if (display_on_) hal::backlight::fade(lightPct(), 400);
}

// One step along LEVELS from the nearest one; at either end the direction turns, so a dark room never jumps
// straight to full light.
void Touch349Board::stepBrightness()
{
  app::DisplayPolicy next = light_;
  setBrightness(next.step());
  light_ = next;  // keeps the direction the step chose (setBrightness set the same level)
}

// Transition frames go straight to the panel: they are not the UI's frames (/screen never shows them).
void Touch349Board::pushAnimFrame(ui::fx::crt::Kind kind, int i, const uint16_t *picture)
{
  ui::fx::crt::draw(kind, i, picture, anim_, WIDTH, HEIGHT, BG, INK);
  hal::display::push_frame(anim_);  // Faulted: the loop restarts the board
}

// Screen off, step by step from the loop (tick): one collapse frame every FRAME_MS, then the light fades out, then the
// backlight supply goes off. Nothing waits, so the loop (and the HTTP requests it serves) runs on in between.
void Touch349Board::pumpTransition(int64_t now_ms)
{
  if (crt_frame_ >= 0 && now_ms >= crt_next_ms_) {
    pushAnimFrame(ui::fx::crt::Kind::Collapse, crt_frame_, anim_src_);
    crt_next_ms_ = now_ms + ui::fx::crt::FRAME_MS;
    if (++crt_frame_ == ui::fx::crt::FRAMES) {
      crt_frame_ = -1;
      hal::backlight::fade(0, OFF_FADE_MS);
      off_at_ms_ = now_ms + OFF_FADE_MS;
    }
  }
  if (off_at_ms_ && crt_frame_ < 0 && now_ms >= off_at_ms_) {
    off_at_ms_ = 0;
    hal::backlight::set(0);
    hal::backlight::power(false);
    Adc_LoadStep();  // the backlight's current is gone: the rise that follows is no charger
  }
}

// The rest of a screen-off transition, now (power off, cut-off, night sleep: the board stops right after).
void Touch349Board::finishDisplayOff()
{
  while (crt_frame_ >= 0 || off_at_ms_) {
    int64_t now_ms = (esp_timer_get_time() / 1000);
    int64_t due = crt_frame_ >= 0 ? crt_next_ms_ : off_at_ms_;
    if (due > now_ms) vTaskDelay(pdMS_TO_TICKS((uint32_t)(due - now_ms)) + 1);
    pumpTransition((esp_timer_get_time() / 1000));
  }
}

// Power on through the legacy bridge (Degraded only; goes with the bridge in stage 5): the unfold, played at once.
void Touch349Board::unfold(const uint16_t *to)
{
  for (int i = 0; i < ui::fx::crt::FRAMES; i++) {
    pushAnimFrame(ui::fx::crt::Kind::Unfold, i, to);
    if (i == ui::fx::crt::UNFOLD_LIGHT_FRAME) hal::backlight::fade(lightPct(), ui::fx::crt::UNFOLD_LIGHT_MS);
    vTaskDelay(pdMS_TO_TICKS(ui::fx::crt::FRAME_MS));
  }
}

void Touch349Board::show(const uint16_t *landscape)
{
  if (!landscape) {
    return;
  }
  if (!ui::isOwner()) {
    // Not the main loop, which owns LVGL: HTTP handlers reach the board through DeviceApi's queue (core/DeviceApi.h),
    // so nothing should come here. Defensive: draw nothing; the loop redraws the page on its next pass.
    state.dirty = true;
    return;
  }
  ui::screens::leave();  // a bridge page is up
  syncOverlays(false);
  const uint16_t *out = landscape;
  if (!display_on_) {
    return;
  }
  if (unfold_next_ && anim_) {
    unfold(out);
  } else if (unfold_next_) {
    hal::backlight::set(lightPct());
  }
  unfold_next_ = false;
  ui::present(out);
}

// The UI's last completed frame (02-target-architecture.md 4.6): overlays included, transitions never.
bool Touch349Board::snapshot(uint8_t *out)
{
  const uint16_t *frame = ui::frame();
  if (!frame) {
    return false;
  }
  memcpy(out, frame, frameBytes());
  return true;
}

bool Touch349Board::acceptFrame(const uint8_t *buf, size_t len, uint8_t *out) const
{
  if (len != frameBytes()) {
    return false;
  }
  memcpy(out, buf, len);
  return true;
}

// The RTC is read again only once the second it last showed should be over: about once a second instead of on every
// pass of the main loop. sec_ms_ is when that second was first seen (late by at most one loop sleep, so the next read
// is never early); until a read shows the next second, every call reads again.
DateTime Touch349Board::now()
{
  int64_t ms = (esp_timer_get_time() / 1000);
  if (rtc_valid_ && ms - sec_ms_ < 1000) return rtc_now_;
  rtcTimeStruct_t t;
  Rtc_GetTime(&t);
  DateTime d = { t.year, t.month, t.day, t.hour, t.minute, t.second };
  if (!rtc_valid_ || d.second != rtc_now_.second) {
    sec_ms_ = ms;
    rtc_valid_ = true;
  }
  rtc_now_ = d;
  return d;
}

void Touch349Board::setTime(const DateTime &t)
{
  Rtc_SetTime(t.year, t.month, t.day, t.hour, t.minute, t.second);
  rtc_valid_ = false;
}

// Asleep until the next touch read is due while a finger is down or the expander signalled; otherwise until the
// brightness overlay goes, at most LOOP_IDLE_MS. Touches and buttons wake the loop through their interrupts.
uint32_t Touch349Board::idleMs()
{
  int64_t now_ms = (esp_timer_get_time() / 1000);
  uint32_t wait = LOOP_IDLE_MS;
  if (hal::touch::active(touching_)) {
    int64_t since = now_ms - last_poll_ms_;
    wait = since >= TOUCH_POLL_MS ? 0 : (uint32_t)(TOUCH_POLL_MS - since);
  }
  if (level_until_ms_) {
    int64_t left = level_until_ms_ - now_ms;
    wait = std::min(wait, left > 0 ? (uint32_t)std::min<int64_t>(left, wait) : 0u);
  }
  if (crt_frame_ >= 0 || off_at_ms_) {  // the screen-off transition's next step
    int64_t left = (crt_frame_ >= 0 ? crt_next_ms_ : off_at_ms_) - now_ms;
    wait = std::min(wait, left > 0 ? (uint32_t)std::min<int64_t>(left, wait) : 0u);
  }
  return wait;
}

Sensors Touch349Board::readSensors()
{
  Sensors s;  // no temperature/humidity sensor on this board
  Adc_Update();
  s.battery_v = Adc_GetSmoothedVoltage();
  power_.batteryReading(s.battery_v, false);
  s.battery_pct = Adc_GetBatteryLevel();
  s.charging = Adc_IsCharging();
  return s;
}

// The speaker belongs to the radio (Radio.cpp), not to the core's Audio module.
int Touch349Board::ownSpeakerVolume() const
{
  return Radio_Ready() ? Radio_Volume() : -1;
}

void Touch349Board::setOwnSpeakerVolume(int pct)
{
  Radio_SetVolume(pct);
}

void Touch349Board::ownSpeakerBeep(int hz, int ms)
{
  Radio_Beep(hz, ms);
}

// Touch down/up into gestures for the gadget: horizontal swipe, vertical swipe, long press (fires while held), tap.
// The classification is the pure gesture::Tracker (ui/runtime/gesture.h, host-tested); this delivers its results.
static Gesture toGadget(gesture::Kind k)
{
  switch (k) {
    case gesture::Kind::LongPress: return Gesture::LongPress;
    case gesture::Kind::SwipeLeft: return Gesture::SwipeLeft;
    case gesture::Kind::SwipeRight: return Gesture::SwipeRight;
    case gesture::Kind::SwipeUp: return Gesture::SwipeUp;
    case gesture::Kind::SwipeDown: return Gesture::SwipeDown;
    default: return Gesture::Tap;
  }
}

// The bridge screen's press, move and release (ui/runtime), from a finger or from /cmd touch.
void Touch349Board::touchDown(int x, int y, int64_t ms)
{
  gesture_.down(x, y, ms);
  Apps_Touch(true, x, y);
  if (Gadget_TouchDown(x, y)) gesture_.markUsed();
}

void Touch349Board::touchMove(int x, int y, int64_t ms)
{
  if (gesture_.move(x, y, ms)) Gadget_Gesture(Gesture::LongPress, gesture_.x0(), gesture_.y0());
}

void Touch349Board::touchUp()
{
  Apps_Touch(false, gesture_.x(), gesture_.y());
  gesture::Kind k = gesture_.up();
  if (k != gesture::Kind::None) Gadget_Gesture(toGadget(k), gesture_.x0(), gesture_.y0());
}

// "tap,x,y" (also hold, left, right, up, down, and the bare finger edges press and release) in screen pixels: a gesture
// without a finger (screenshots, tests). It goes through LVGL's input like a finger, on the loop's next pass.
std::string Touch349Board::injectTouch(const std::string &arg)
{
  size_t c1 = arg.find(','), c2 = c1 == std::string::npos ? c1 : arg.find(',', c1 + 1);
  if (c2 == std::string::npos) return "{\"error\":\"tap|hold|left|right|up|down|press|release,x,y\"}";
  std::string kind = arg.substr(0, c1);
  int x = atoi(arg.substr(c1 + 1, c2 - c1 - 1).c_str()), y = atoi(arg.substr(c2 + 1).c_str());
  // An unknown kind is a tap, as before stage 1.
  if (!ui::touchInject(kind.c_str(), x, y) && !ui::touchInject("tap", x, y)) return "{\"error\":\"touch queue full\"}";
  return "{\"ok\":true}";
}

// The buttons' events and what they ask for are app::Buttons (app/buttons.h); this samples the pins and acts.
void Touch349Board::checkButtons(int64_t now_ms)
{
  bool pwr = hal::buttons::pwr(), boot = hal::buttons::boot();
  if (pwr || boot) last_input_ms_ = now_ms;
  unsigned ev = buttons_.sample(pwr, boot, now_ms);
  for (app::Buttons::Event e : { app::Buttons::PwrHold, app::Buttons::PwrTap, app::Buttons::BootHold, app::Buttons::BootTap }) {
    if (!(ev & e)) continue;
    bool tap = e == app::Buttons::PwrTap || e == app::Buttons::BootTap;
    switch (app::buttonResponse(e, tap && Gadget_ButtonPressed(), display_on_)) {
      case app::ButtonResponse::ScreenOn: setDisplayOn(true); break;
      case app::ButtonResponse::ScreenOff: setDisplayOn(false); break;
      case app::ButtonResponse::StepBrightness: stepBrightness(); break;
      case app::ButtonResponse::PowerOff: power_.powerOff(); break;
      case app::ButtonResponse::WifiReset:
        setDisplayOn(true);
        showNotice(T("Resetting Wi-Fi"), T("The setup network will open"));
        vTaskDelay(pdMS_TO_TICKS(1500));
        Net_ResetWifi();
        break;
      case app::ButtonResponse::None: break;
    }
  }
}

// Knock diagnostics: knocks since boot, the biggest jump off the baseline (g) in the last ~4 s, accelerometer reads
// per second.
std::string Touch349Board::statusExtra() const
{
  char knock[80];
  snprintf(knock, sizeof(knock), ",\"knock_n\":%lu,\"knock_peak\":%.3f,\"imu_hz\":%lu", (unsigned long)Motion_KnockCount(),
           Motion_KnockPeak(), (unsigned long)Motion_ReadRate());
  return knock;
}

// Before the pages tick, so a gesture's page change or redraw is drawn on the same loop round.
void Touch349Board::tick(const DateTime &now)
{
  pumpTransition((esp_timer_get_time() / 1000));
  pollInput();
  Gadget_Tick(now);
}

// The buttons every loop round, the glass every TOUCH_POLL_MS; with the screen off a touch only wakes it.
void Touch349Board::pollInput()
{
  int64_t now_ms = (esp_timer_get_time() / 1000);
  checkButtons(now_ms);
  if (level_until_ms_ && now_ms - level_until_ms_ > 0) {
    level_until_ms_ = 0;
    state.dirty = true;  // overlay gone: redraw what is under it
  }
  if (now_ms - last_poll_ms_ >= TOUCH_POLL_MS) {
    last_poll_ms_ = now_ms;
    int x = 0, y = 0;
    bool down = hal::touch::wanted(touching_) && hal::touch::read(x, y);
    if (down) last_input_ms_ = now_ms;
    if (!display_on_) {
      if (down && !touching_) {
        setDisplayOn(true);  // a touch wakes the dark screen, and does nothing else
      }
      touching_ = down;
      swallow_touch_ = true;  // the release must not turn into a gesture
      ui::touchCancel();
    } else if (swallow_touch_) {
      touching_ = down;
      if (!down) swallow_touch_ = false;
      ui::touchCancel();
    } else {
      touching_ = down;
      ui::touchSample(down, x, y, now_ms);  // through LVGL's input to the bridge screen: touchDown, touchMove, touchUp
    }
  }
}

#endif  // BOARD_TOUCH349
