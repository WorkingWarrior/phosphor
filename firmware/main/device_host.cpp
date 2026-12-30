// The device's wiring (device_host.h): what Touch349Board did, as hosts over app, ui and hal.

#include "device_host.h"

#include <algorithm>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include "model_host.h"
#include "../src/app/buttons.h"
#include "../src/app/display_policy.h"
#include "../src/app/power.h"
#include "../src/app/lang/Lang.h"
#include "../src/app/motion/Motion.h"
#include "../src/app/settings/Settings.h"
#include "../src/core/Diag.h"
#include "../src/core/Loop.h"
#include "../src/core/state.h"
#include "../src/hal/battery.h"
#include "../src/hal/board.h"
#include "../src/hal/buttons.h"
#include "../src/hal/expander.h"
#include "../src/hal/rtc.h"
#include "../src/model/ui_model.h"
#include "../src/ui/runtime/runtime.h"
#include "../src/ui/screens/input.h"
#include "../src/ui/screens/render.h"
#include "../src/ui/screens/pages.h"

namespace display = app::display;

namespace {

// The main loop sleeps at most this long with nothing to poll.
constexpr uint32_t LOOP_IDLE_MS = 50;

int64_t msNow() { return esp_timer_get_time() / 1000; }

// The IMU shares the expander interrupt line with touch (hal/board.h).
void IRAM_ATTR expanderEdge()
{
  Motion_ExpanderEdge();
  Loop_WakeFromIsr();
}

// What the power manager asks of the device.
struct PowerHost final : app::PowerHost {
  DateTime now() override { return deviceNow(); }
  bool displayIsOn() const override { return display::on(); }
  void setDisplayOn(bool on) override { display::setOn(on); }
  void displayOffNow() override { display::offNow(); }
  void notice(const char *title, const char *line) override { deviceShowNotice(T(title), T(line)); }
  NightInputs nightInputs(const DateTime &t) override { return pagesNightInputs(t); }
  void sensorsSleep(bool asleep) override { Motion_Sleep(asleep); }
  void clockStale() override { hal::rtc::stale(); }
  void wokeByHand() override
  {
    ui::touchWoke();
    app::Buttons &b = app::keys::state();
    b.rearmPwr(hal::buttons::pwr());
    if (hal::buttons::boot()) b.bootUsed(msNow());
  }
  void pwrUsed() override { app::keys::state().rearmPwr(true); }
};

PowerHost power_host;

// The panel (hal/display.h) and the LVGL runtime over it; then what V2 moved onto the expander: the backlight enable
// and the touch interrupt.
void beginPanel()
{
  hal::board::beginDisplay();
  ui::Hooks hooks = {};
  hooks.down = ui::screens::touchDown;
  hooks.move = ui::screens::touchMove;
  hooks.up = [](int, int, int64_t) { ui::screens::touchUp(); };
  hooks.pushed = [](uint32_t us, bool ok) {
    if (ok) diag::framePushed(us);
    else diag::flushTimeout(us);
  };
  hooks.composed = [](uint32_t us) {  // a scene drawing itself in the refresh is content (render), not compose
    uint32_t scene = ui::screens::takeSceneUs();
    diag::frameComposed(us > scene ? us - scene : 0);
  };
  diag::setUiHeapSource([] {
    ui::HeapUse h = ui::heapUse();
    return diag::UiHeap{ h.used, h.peak, h.blocks };
  });
  if (!ui::init(hooks)) {
    // ui::init released what it had made and runs Degraded: pictures straight to the panel, touch without LVGL.
    ESP_LOGE("main", "UI runtime unavailable (out of memory): running without LVGL");
  }
  hal::board::beginExpanderLines(expanderEdge);
}

}  // namespace

bool deviceBegin()
{
  hal::board::begin(Loop_WakeFromIsr);  // either key changed: the loop reads them (app::keys::poll)
  app::keys::begin({ model::pages::buttonPressed, resetWifi });

  // The pixel scenes' surface, and the screen transitions' frame (PSRAM).
  static uint16_t *canvas = (uint16_t *)heap_caps_calloc(hal::board::FRAME_BYTES, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!canvas || !ui::transitionsBegin()) {
    ESP_LOGE("main", "out of memory for canvas");
    return false;
  }
  beginPanel();
  static const display::Host display_host = {
    [] { state.dirty = true; },
    [] { deviceRender(deviceNow()); },
    ui::collapseBegin,
    ui::collapsePump,
    ui::collapsing,
    ui::collapseDue,
    ui::collapseStop,
    ui::suspend,
    ui::resume,
  };
  display::begin(display_host);
  app::power().begin(&power_host);
  static const ui::screens::Panel panel = {
    display::on,
    display::takeUnfold,
    [] { display::light(0); },
    [](const uint16_t *picture) { ui::unfold(picture, display::light); },
    display::level,
    app::DisplayPolicy::LEVELS,
    app::DisplayPolicy::LEVEL_COUNT,
  };
  ui::screens::beginRender(panel, canvas);
  pagesBegin(canvas, hal::board::bus(), [](bool on) { hal::expander::setAmp(on); });
  if (hal::board::touchIrq()) Motion_UseWakeInterrupt();
  return true;
}

DateTime deviceNow()
{
  hal::rtc::Time t = hal::rtc::now();
  return { t.year, t.month, t.day, t.hour, t.minute, t.second };
}

void deviceSetTime(const DateTime &t) { hal::rtc::set({ t.year, t.month, t.day, t.hour, t.minute, t.second }); }

void deviceReadSensors()
{
  Adc_Update();
  state.batt_v = Adc_GetSmoothedVoltage();
  app::power().batteryReading(state.batt_v, false);
  state.batt_pct = Adc_GetBatteryLevel();
  state.charging = Adc_IsCharging();
}

void deviceTick(const DateTime &now)
{
  int64_t now_ms = msNow();
  display::tick(now_ms);
  app::keys::poll(now_ms);
  // The glass every TOUCH_POLL_MS; with the screen off a touch only wakes it.
  ui::TouchPoll touch = ui::pollTouch(now_ms, display::on());
  if (touch.down) app::power().noteInput(now_ms);
  if (touch.wake) display::setOn(true);
  model::pages::tick(modelTime(now));
}

void deviceRender(const DateTime &now) { ui::screens::render(modelTime(now), (const uint16_t *)state.image); }

uint32_t deviceFrameMs() { return display::on() ? model::pages::frameMs(model::nav().page) : 0; }

// Asleep until the next touch read is due while a finger is down or the expander signalled; otherwise until the
// brightness overlay goes or the screen-off transition's next step, at most LOOP_IDLE_MS. Touches and buttons wake the
// loop through their interrupts.
uint32_t deviceIdleMs()
{
  int64_t now_ms = msNow();
  return display::waitMs(now_ms, ui::touchWaitMs(now_ms, LOOP_IDLE_MS));
}

// app::Power logs what changed and sleeps for the night when it may. V2 only: the wake-up by touch needs the expander
// interrupt on GPIO8. Idle: nobody has touched the bar for settings::sleepAfterS().
void deviceSleepIfDue()
{
  bool idle = hal::board::touchIrq() && hal::expander::present() &&
              msNow() - app::power().lastInput() >= settings::sleepAfterS() * 1000LL && !ui::touching() &&
              !app::keys::state().down();
  app::power().tick(idle);
}

void deviceShowSetup(const char *ap_name)
{
  display::setOn(true);  // the portal needs someone to read it
  ui::screens::showSetup(ap_name);
}

void deviceShowNotice(const char *title, const char *line) { ui::screens::showNotice(title, line); }
