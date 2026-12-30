#ifdef BOARD_TOUCH349

#include "model_host.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_timer.h>
#include "../src/app/clock_play.h"
#include "../src/app/lang/Lang.h"
#include "../src/app/motion/Motion.h"
#include "../src/app/radio/Radio.h"
#include "../src/app/settings/Settings.h"
#include "../src/app/weather/Weather.h"
#include "../src/core/Assets.h"
#include "../src/core/UpdateCheck.h"
#include "../src/core/Wifi.h"
#include "../src/core/net.h"
#include "../src/core/state.h"
#include "../src/hal/weekday.h"
#include "../src/model/ui_model.h"
#include "../src/ui/scenes/px.h"
#include "../src/ui/scenes/study.h"
#include "../src/ui/scenes/surface.h"
#include "../src/ui/screens/page_art.h"
#include "board/Touch349Board.h"
#include "pages/Theme.h"

namespace cp = app::clock_play;

static void battery(int &pct, float &volts, bool &charging)
{
  pct = state.batt_pct;
  volts = state.batt_v;
  charging = state.charging;
}

static void resetWifi()
{
  board().setDisplayOn(true);
  touch349().showNotice(T("Resetting Wi-Fi"), T("The setup network will open"));
  vTaskDelay(pdMS_TO_TICKS(1500));
  Net_ResetWifi();
}

static bool themeSet(const std::string &name)
{
  theme::Id t = theme::fromName(name);
  if (t >= theme::COUNT) return false;
  theme::set(t);
  return true;
}

static const model::Host HOST = {
  []() -> int64_t { return esp_timer_get_time() / 1000; },
  []() { state.dirty = true; },
  battery,
  []() { return state.name; },
  UpdateCheck_Newer,
  UpdateCheck_Site,
  Net_Connected,
  Wifi_Ssid,
  Net_Ip,
  Net_Rssi,
  resetWifi,
  []() { return board().brightness(); },
  [](int pct, bool show_level) { board().setBrightness(pct, show_level); },
  []() { return board().displayOn(); },
  []() { return board().dimLevel(); },
  [](int pct) { board().setDim(pct); },
  []() { return theme::def().key; },
  []() { return theme::def().name; },
  [](int dir) { theme::set((theme::Id)((theme::current() + dir + theme::COUNT) % theme::COUNT)); },
  themeSet,
  theme::naturalScenes,
  theme::setNaturalScenes,
  ui::screens::clockFrameMs,
  ui::screens::sceneTap,
  ui::screens::sceneHold,
  ui::screens::sceneTick,
  ui::screens::snow,
  ui::screens::settingsGeometry,
  ui::screens::menuTile,
  ui::screens::scoreResetKey,
  ui::screens::blackjackSpotId,
  ui::screens::runnerScale,
  ui::screens::runnerAnimated,
};

void pagesBegin(uint16_t *canvas, I2cMasterBus *bus, void (*amp)(bool))
{
  model::setHost(HOST);
  surface::set(canvas);
  assets::begin();
  settings::begin();
  cp::begin();
  px::begin();
  int old_theme = cp::oldTheme();  // pre-1.1 scene colors, migrated once
  theme::begin(old_theme);
  if (old_theme >= 0) cp::dropOldTheme();
  cp::loadAlarmAndTimer();
  Radio_Begin(bus, amp);
  Radio_SetVolume(cp::savedVolume());
  // the radio starts silent: only select the saved station. Radio_Play here would send the radio task a connect,
  // which could reach lwIP before Net_Begin has created the TCP/IP stack (an assert)
  Radio_Select(cp::savedStation());
  model::pages::begin();
  Weather_Begin();
  UpdateCheck_Begin([]() { return Radio_Active(); });  // check only; waits while the radio plays
  Motion_Begin(bus);
}

model::Time modelTime(const DateTime &now)
{
  return { now.year, now.month, now.day, now.hour, now.minute, now.second, weekday(now.year, now.month, now.day) };
}

NightInputs pagesNightInputs(const DateTime &now)
{
  using Phase = app::EggTimer::Phase;
  NightInputs in;
  in.sleep_mode = settings::sleepMode();
  in.has_window = settings::nightWindow(settings::nightMode(), in.start_min, in.end_min);
  in.year = now.year;
  in.hour = now.hour;
  in.minute = now.minute;
  in.second = now.second;
  in.ringing = cp::alarm().ringing();
  in.timer_busy = cp::egg().phase() == Phase::Running || cp::egg().phase() == Phase::Done;
  in.radio_active = Radio_Active();
  in.study = Study_Running();
  in.alarm_on = cp::alarm().on;
  in.alarm_min = cp::alarm().hour * 60 + cp::alarm().minute;
  return in;
}

#endif
