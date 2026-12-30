#ifdef BOARD_TOUCH349

#include "model_host.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <cctype>
#include <cstdlib>
#include <esp_chip_info.h>
#include <esp_clk_tree.h>
#include <esp_heap_caps.h>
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
#include "../src/ui/scenes/page_art.h"
#include "../src/ui/screens/pages.h"
#include "board/Touch349Board.h"
#include "../src/app/settings/ThemePref.h"
#include "../src/ui/theme/theme_def.h"

namespace cp = app::clock_play;

static void battery(int &pct, float &volts, bool &charging)
{
  pct = state.batt_pct;
  volts = state.batt_v;
  charging = state.charging;
}

static void systemFacts(model::SystemFacts &f)
{
  esp_chip_info_t chip;
  esp_chip_info(&chip);
  uint32_t cpu_hz = 0;
  esp_clk_tree_src_get_freq_hz(SOC_MOD_CLK_CPU, ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED, &cpu_hz);
  f.firmware = FW_VERSION;
  f.chip_rev = chip.revision;
  f.cpu_mhz = (unsigned)(cpu_hz / 1000000);
  f.psram_free_kb = (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024);
  f.psram_total_kb = (unsigned)(heap_caps_get_total_size(MALLOC_CAP_SPIRAM) / 1024);
  f.heap_free_kb = (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024);
}

static void resetWifi()
{
  board().setDisplayOn(true);
  touch349().showNotice(T("Resetting Wi-Fi"), T("The setup network will open"));
  vTaskDelay(pdMS_TO_TICKS(1500));
  Net_ResetWifi();
}

// The theme: the UI's (ui/theme), saved by app/settings/ThemePref by key, so the list can change without moving
// anyone's choice.
namespace th = ui::theme;

static const th::ThemeDef &themeDef() { return th::def(th::inUse()); }

static void themeUse(th::Id id)
{
  if ((int)id >= th::COUNT) return;
  theme_pref::setKey(th::def(id).key);
  th::use(id, theme_pref::natural());
}

static void themeStep(int dir) { themeUse((th::Id)(((int)th::inUse() + dir + th::COUNT) % th::COUNT)); }

// A key (case-insensitive) or an index; false when unknown.
static bool themeSet(const std::string &name)
{
  th::Id id = th::fromKey(name.c_str());
  if ((int)id >= th::COUNT && name.length() && isdigit((unsigned char)name[0]) && atol(name.c_str()) < th::COUNT)
    id = (th::Id)atol(name.c_str());
  if ((int)id >= th::COUNT) return false;
  themeUse(id);
  return true;
}

static void setNatural(bool on)
{
  theme_pref::setNatural(on);
  th::use(th::inUse(), on);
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
  systemFacts,
  resetWifi,
  []() { return board().brightness(); },
  [](int pct, bool show_level) { board().setBrightness(pct, show_level); },
  []() { return board().displayOn(); },
  []() { return board().dimLevel(); },
  [](int pct) { board().setDim(pct); },
  []() { return themeDef().key; },
  []() { return themeDef().name; },
  themeStep,
  themeSet,
  theme_pref::natural,
  setNatural,
  scenes::clockFrameMs,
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
  theme_pref::begin(old_theme);
  if (old_theme >= 0) cp::dropOldTheme();
  th::Id id = th::fromKey(theme_pref::key().c_str());
  th::use((int)id < th::COUNT ? id : th::Id::Vfd, theme_pref::natural());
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
