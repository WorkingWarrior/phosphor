#ifdef BOARD_TOUCH349

// Hardware side of the Waveshare ESP32-S3-Touch-LCD-3.49: pins, panel, touch, clock, battery. Pages are in Touch349Ui.cpp.
// Pin map and panel setup follow Waveshare's Arduino examples (Examples/Arduino/09_LVGL_V8_Test).

#include "Touch349Board.h"
#include "../../ui/screens/screens.h"
#include "Touch349Pins.h"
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

#define BUTTON_DEBOUNCE_MS 30
#define POWER_OFF_HOLD_MS 3000
#define WIFI_RESET_HOLD_MS 5000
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

// Either button changed: wake the main loop, which reads them (checkButtons).
static void IRAM_ATTR buttonIsr(void *)
{
  Board_WakeLoopFromIsr();
}

// An input with the pull-up; with an isr, it runs on the given edges.
static void inputPullup(int pin, gpio_int_type_t edges = GPIO_INTR_DISABLE, gpio_isr_t isr = nullptr)
{
  gpio_config_t c = {};
  c.pin_bit_mask = 1ULL << pin;
  c.mode = GPIO_MODE_INPUT;
  c.pull_up_en = GPIO_PULLUP_ENABLE;
  c.intr_type = edges;
  ESP_ERROR_CHECK(gpio_config(&c));
  if (isr) {
    static bool service = false;  // installed once; a second install only logs an error
    if (!service) {
      esp_err_t err = gpio_install_isr_service(0);
      if (err != ESP_ERR_INVALID_STATE) ESP_ERROR_CHECK(err);  // INVALID_STATE: someone else installed it already
      service = true;
    }
    ESP_ERROR_CHECK(gpio_isr_handler_add((gpio_num_t)pin, isr, nullptr));
  }
}


void Touch349Board::begin()
{
  inputPullup(BOOT_PIN, GPIO_INTR_ANYEDGE, buttonIsr);
  inputPullup(PWR_PIN, GPIO_INTR_ANYEDGE, buttonIsr);
  pwr_armed_ = !pinLow(PWR_PIN);
  initExpander();
  Rtc_Setup(&i2c_, RTC_ADDR);
  Adc_PortInit();
  hal::touch::begin(touch_i2c_.Get_I2cBusHandle());

  canvas_ = (uint16_t *)heap_caps_calloc((size_t)WIDTH * HEIGHT, sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  anim_ = (uint16_t *)heap_caps_malloc((size_t)WIDTH * HEIGHT * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!canvas_ || !anim_) {
    ESP_LOGE("touch349", "out of memory for canvas");
    return;
  }
  page_.begin(canvas_, WIDTH, HEIGHT);
  // Light text on a near-black ground.
  page_.setColors(0xEF5D, 0x0841);

  initPanel();
  initBacklight();
  powerBegin();
  static Touch349Board *self = this;
  Gadget_Begin(canvas_, &i2c_, [](bool on) { self->setAmp(on); });
  if (touch_irq_) Motion_UseWakeInterrupt();
}

// The battery switch only stays closed while EXIO6 is high; on USB power it does not matter, on battery the board
// would switch itself off after release of the PWR key otherwise.
void Touch349Board::initExpander()
{
  i2c_device_config_t cfg = {};
  cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  cfg.device_address = TCA9554_ADDR;
  cfg.scl_speed_hz = 300000;
  if (i2c_master_bus_add_device(i2c_.Get_I2cBusHandle(), &cfg, &expander_) != ESP_OK) {
    ESP_LOGE("touch349", "TCA9554 not found");
    return;
  }
  expander_mx_ = xSemaphoreCreateMutex();
  setPowerLatch(true);  // level first, then make it an output
  setExpanderBit(TCA_EXIO_AMP, false);
  uint8_t config = 0xff;
  i2c_.i2c_read_buff(expander_, TCA_REG_CONFIG, &config, 1);
  config &= ~((1 << TCA_EXIO_BATTERY_LATCH) | (1 << TCA_EXIO_AMP));
  i2c_.i2c_write_buff(expander_, TCA_REG_CONFIG, &config, 1);
}

void Touch349Board::setPowerLatch(bool closed) { setExpanderBit(TCA_EXIO_BATTERY_LATCH, closed); }

void Touch349Board::setAmp(bool on) { setExpanderBit(TCA_EXIO_AMP, on); }

// Read-modify-write of one expander output; the radio task and the UI loop both get here.
void Touch349Board::setExpanderBit(int bit, bool on)
{
  if (!expander_) {
    return;
  }
  if (expander_mx_) xSemaphoreTake(expander_mx_, portMAX_DELAY);
  uint8_t value = 0xff;
  i2c_.i2c_read_buff(expander_, TCA_REG_OUTPUT, &value, 1);
  if (on) {
    value |= 1 << bit;
  } else {
    value &= ~(1 << bit);
  }
  i2c_.i2c_write_buff(expander_, TCA_REG_OUTPUT, &value, 1);
  if (expander_mx_) xSemaphoreGive(expander_mx_);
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
    setExpanderBit(TCA_EXIO_V2_BL_EN, true);
    inputPullup(V2_EXIO_INT_PIN, GPIO_INTR_NEGEDGE, exioIsr);
    touch_irq_ = true;
    if (expander_) {
      hal::touch::useIrq(V2_EXIO_INT_PIN, [] { self->clearExpanderIrq(); });
      uint8_t config = 0xff;
      i2c_.i2c_read_buff(expander_, TCA_REG_CONFIG, &config, 1);
      config &= ~(1 << TCA_EXIO_V2_BL_EN);
      i2c_.i2c_write_buff(expander_, TCA_REG_CONFIG, &config, 1);
    } else {
      hal::touch::useIrq(V2_EXIO_INT_PIN, nullptr);
    }
  }
}

void Touch349Board::initBacklight()
{
  ledc_timer_config_t timer = {};
  timer.speed_mode = LEDC_LOW_SPEED_MODE;
  timer.duty_resolution = LEDC_TIMER_8_BIT;
  timer.timer_num = LEDC_TIMER_3;
  timer.freq_hz = 50 * 1000;
  timer.clk_cfg = LEDC_USE_RC_FAST_CLK;
  ESP_ERROR_CHECK_WITHOUT_ABORT(ledc_timer_config(&timer));

  ledc_channel_config_t channel = {};
  channel.gpio_num = v2_ ? V2_LCD_BL_PIN : V1_LCD_BL_PIN;
  channel.speed_mode = LEDC_LOW_SPEED_MODE;
  channel.channel = LEDC_CHANNEL_1;
  channel.timer_sel = LEDC_TIMER_3;
  Prefs prefs;
  prefs.begin("rlcd", true);
  light_.setBrightness(prefs.getUChar("bright", light_.brightness()));
  prefs.end();
  channel.duty = 256;  // dark (active low) until the first picture comes in with the power-on transition
  channel.hpoint = 0;
  ESP_ERROR_CHECK_WITHOUT_ABORT(ledc_channel_config(&channel));
  // Fades run in the LEDC hardware: the loop does not wait for them (stage 2; they were 10 ms vTaskDelay steps).
  fade_ok_ = ledc_fade_func_install(0) == ESP_OK;
}

// The backlight driver is active low (as in Waveshare's demo): full duty (256 of 8 bits) is dark, 0 is full light.
static uint32_t dutyOf(int pct) { return (100 - std::clamp(pct, 0, 100)) * 256 / 100; }

void Touch349Board::setDuty(int pct)
{
  if (fade_ok_) {
    ledc_fade_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);  // a fade still running would overwrite the duty
    ledc_set_duty_and_update(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, dutyOf(pct), 0);
    return;
  }
  ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, dutyOf(pct));
  ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
}

// Linear glide in the LEDC hardware from the duty it has now (from_pct only matters without the fade driver). wait:
// return when it is done (the display-off path, which switches the supply off after it); otherwise at once. A new
// fade or setDuty replaces one still running.
void Touch349Board::fadeBacklight(int from_pct, int to_pct, int ms, bool wait)
{
  if (!fade_ok_) {
    setDuty(to_pct);
    return;
  }
  (void)from_pct;
  ledc_fade_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
  ledc_set_fade_time_and_start(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, dutyOf(to_pct), std::max(ms, 1),
                               wait ? LEDC_FADE_WAIT_DONE : LEDC_FADE_NO_WAIT);
}

// Shows the level overlay at once (unless the caller shows the level itself), then the light glides to the new level.
// With the screen off it only stores it.
void Touch349Board::setBrightness(int pct, bool show_level)
{
  int from = lightPct();
  light_.setBrightness(pct);  // a hand on the brightness wins over night mode / low-battery dimming
  if (display_on_) {
    if (show_level) {
      level_until_ms_ = (esp_timer_get_time() / 1000) + LEVEL_SHOW_MS;
      render(now());
    }
    fadeBacklight(from, lightPct(), 90);
  }
  Prefs prefs;
  prefs.begin("rlcd", false);
  prefs.putUChar("bright", light_.brightness());
  prefs.end();
}

// Dims (or ends the dimming) without saving: night mode and the low-battery prompt. Never below the panel's minimum.
void Touch349Board::setDim(int pct)
{
  int from = lightPct();
  light_.setDim(pct);
  if (display_on_) fadeBacklight(from, lightPct(), 400);
}

// One step along LEVELS from the nearest one; at either end the direction turns, so a dark room never jumps
// straight to full light.
void Touch349Board::stepBrightness()
{
  app::DisplayPolicy next = light_;
  setBrightness(next.step());
  light_ = next;  // keeps the direction the step chose (setBrightness set the same level)
}

static void fill565(uint16_t *buf, uint16_t color, int count)
{
  for (int i = 0; i < count; i++) {
    buf[i] = color;
  }
}

static float easeOutQuart(float t)
{
  float u = 1 - t;
  return 1 - u * u * u * u;
}

#define SQUEEZE_FRAMES 6
#define SHRINK_FRAMES 4
// The squeeze was timed with a 21 ms push; pushes are faster now, so animation frames are padded to keep its pace.
#define ANIM_PUSH_MS 21

// Transition frames go straight to the panel: they are not the UI's frames (/screen never shows them).
void Touch349Board::pushAnim(const uint16_t *frame)
{
  int64_t t0 = (esp_timer_get_time() / 1000);
  if (hal::display::push_frame(frame) == hal::display::PushResult::Faulted) return;  // the loop restarts the board
  int64_t spent = (esp_timer_get_time() / 1000) - t0;
  if (spent < ANIM_PUSH_MS) {
    vTaskDelay(pdMS_TO_TICKS((uint32_t)(ANIM_PUSH_MS - spent)));
  }
}

// Frame k of 0..SQUEEZE_FRAMES: the picture squeezed to a band of rows around the middle, heating toward ink as it
// narrows (k = 0: untouched, last: a 2 px line).
static void drawSqueeze(uint16_t *dst, const uint16_t *src, int w, int h, float t, uint16_t bg, uint16_t ink)
{
  int band = std::max(2, (int)lroundf(h * (1 - t)));
  int glow = (int)(t * t * 256);
  int top = (h - band) / 2;
  fill565(dst, bg, w * h);
  for (int y = 0; y < band; y++) {
    const uint16_t *row = src + ((y * h) / band) * w;
    uint16_t *out = dst + (top + y) * w;
    for (int x = 0; x < w; x++) {
      out[x] = mix565(row[x], ink, glow);
    }
  }
}

// The 2 px line shortened to a given width, centered.
static void drawLine(uint16_t *dst, int w, int h, int line_w, uint16_t bg, uint16_t ink)
{
  fill565(dst, bg, w * h);
  int x0 = (w - line_w) / 2;
  for (int y = h / 2 - 1; y <= h / 2; y++) {
    fill565(dst + y * w + x0, ink, line_w);
  }
}

void Touch349Board::collapse(const uint16_t *from)
{
  for (int f = 1; f <= SQUEEZE_FRAMES; f++) {
    drawSqueeze(anim_, from, WIDTH, HEIGHT, easeOutQuart((float)f / SQUEEZE_FRAMES), BG, INK);
    pushAnim(anim_);
  }
  for (int f = 1; f <= SHRINK_FRAMES; f++) {
    float t = easeOutQuart((float)f / SHRINK_FRAMES);
    drawLine(anim_, WIDTH, HEIGHT, std::max(6, (int)lroundf(WIDTH * (1 - t))), BG, INK);
    pushAnim(anim_);
  }
}

// The reverse: a dot widens into a line while the light comes up, the line opens into the picture.
void Touch349Board::unfold(const uint16_t *to)
{
  drawLine(anim_, WIDTH, HEIGHT, 6, BG, INK);
  pushAnim(anim_);
  fadeBacklight(0, lightPct(), 60);
  for (int f = 1; f <= SHRINK_FRAMES; f++) {
    float t = easeOutQuart((float)f / SHRINK_FRAMES);
    drawLine(anim_, WIDTH, HEIGHT, std::max(6, (int)lroundf(WIDTH * t)), BG, INK);
    pushAnim(anim_);
  }
  for (int f = SQUEEZE_FRAMES - 1; f >= 1; f--) {
    drawSqueeze(anim_, to, WIDTH, HEIGHT, 1 - easeOutQuart(1 - (float)f / SQUEEZE_FRAMES), BG, INK);
    pushAnim(anim_);
  }
}

void Touch349Board::show(const uint16_t *landscape)
{
  if (!landscape) {
    return;
  }
  if (!ui::isOwner()) {
    // An HTTP handler (/brightness, /display, /cmd ... render under http::lock): LVGL belongs to the main loop, which
    // is parked. It redraws the page on its next pass, which the handler's end wakes.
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
    setDuty(lightPct());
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
  return wait;
}

Sensors Touch349Board::readSensors()
{
  Sensors s;  // no temperature/humidity sensor on this board
  Adc_Update();
  s.battery_v = Adc_GetSmoothedVoltage();
  batteryReading(s.battery_v, false);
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

// Reading the input port releases the expander's interrupt line.
void Touch349Board::clearExpanderIrq()
{
  uint8_t in;
  if (expander_mx_) xSemaphoreTake(expander_mx_, portMAX_DELAY);
  i2c_.i2c_read_buff(expander_, TCA_REG_INPUT, &in, 1);
  if (expander_mx_) xSemaphoreGive(expander_mx_);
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

// PWR: tap = screen off/on, hold = power off. BOOT: tap = next brightness level (or wake), hold = Wi-Fi reset.
// Both act on release, so a hold never also counts as a tap. A PWR press still down from switching the board on is
// ignored until it is let go.
void Touch349Board::checkButtons(int64_t now_ms)
{
  bool pwr = pinLow(PWR_PIN);
  if (pwr || pinLow(BOOT_PIN)) last_input_ms_ = now_ms;
  if (!pwr_armed_) {
    pwr_armed_ = !pwr;
  } else if (pwr) {
    if (!pwr_down_ms_) {
      pwr_down_ms_ = now_ms;
      pwr_held_ = false;
    }
    if (!pwr_held_ && now_ms - pwr_down_ms_ >= POWER_OFF_HOLD_MS) {
      pwr_held_ = true;
      powerOff();
    }
  } else if (pwr_down_ms_) {
    bool tap = !pwr_held_ && now_ms - pwr_down_ms_ > BUTTON_DEBOUNCE_MS;
    pwr_down_ms_ = 0;
    if (tap && Gadget_ButtonPressed()) {
      setDisplayOn(true);
    } else if (tap) {
      setDisplayOn(!display_on_);
    }
  }

  bool boot = pinLow(BOOT_PIN);
  if (boot) {
    if (!boot_down_ms_) {
      boot_down_ms_ = now_ms;
      boot_held_ = false;
    }
    if (!boot_held_ && now_ms - boot_down_ms_ >= WIFI_RESET_HOLD_MS) {
      boot_held_ = true;
      setDisplayOn(true);
      showNotice(T("Resetting Wi-Fi"), T("The setup network will open"));
      vTaskDelay(pdMS_TO_TICKS(1500));
      Net_ResetWifi();
    }
  } else if (boot_down_ms_) {
    bool tap = !boot_held_ && now_ms - boot_down_ms_ > BUTTON_DEBOUNCE_MS;
    boot_down_ms_ = 0;
    if (tap && Gadget_ButtonPressed()) {
      // stopped the alarm
    } else if (tap && display_on_) {
      stepBrightness();
    } else if (tap) {
      setDisplayOn(true);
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
