#ifdef BOARD_TOUCH349

#include "Gadget.h"
#include <math.h>
#include <string.h>
#include "sdkconfig.h"
#include <stdlib.h>
#include <stdio.h>
#include "../../src/core/Str.h"
#include "../../src/app/clock_play.h"
#include "../../src/app/display_policy.h"
#include "../../src/model/ui_model.h"
#include "../../src/model/intents.h"
#include <esp_log.h>
#include <algorithm>
#include <esp_timer.h>
#include "../../src/ui/scenes/weather_art.h"
#include "../../src/ui/scenes/rocket.h"
#include "Apps.h"
#include "../../src/ui/scenes/retro_scene.h"
#include "../../src/core/Prefs.h"
#include "../../src/core/Assets.h"
#include "../../src/core/net.h"
#include "../../src/core/state.h"
#include "../../src/core/UpdateCheck.h"
#include "../../src/ui/scenes/fireplace.h"
#include "../../src/ui/scenes/fishtank.h"
#include "../../src/ui/scenes/hourglass.h"
#include "../../src/ui/scenes/lava.h"
#include "../../src/app/motion/Motion.h"
#include "../../src/ui/scenes/px.h"
#include "../../src/ui/scenes/snowglobe.h"
#include "../../src/app/radio/Radio.h"
#include "../../src/app/radio/RadioLooks.h"
#include "../../src/ui/scenes/radio_art.h"
#include "../../src/app/settings/Settings.h"
#include "SettingsUi.h"
#include "../../src/ui/scenes/seaside.h"
#include "../../src/ui/scenes/sky.h"
#include "../../src/ui/scenes/study.h"
#include "Theme.h"
#include "../../src/ui/scenes/look.h"
#include "../../src/ui/scenes/surface.h"
#include "../../src/ui/scenes/wave.h"
#include "../../src/app/weather/Weather.h"
#include "../../src/hal/weekday.h"


// ---------------------------------------------------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------------------------------------------------


// The swipe ring, its visibility, the auto page, hints, the banner and the gesture rules: model/ui_model.h.
using model::PAGES;
using model::PAGE_COUNT;
static_assert((int)model::Gesture::Tap == (int)Gesture::Tap && (int)model::Gesture::SwipeDown == (int)Gesture::SwipeDown,
              "model::Gesture mirrors Gesture");

static model::RingFilter ringFilter()
{
  model::RingFilter f;
  for (int i = 0; i < PAGE_COUNT; i++) {
    if (PAGES[i].can_hide && settings::pageHidden(PAGES[i].key)) f.hidden |= 1u << i;
  }
  f.tools_listed = Apps_Count(Page::Tools) > 0;
  f.play_listed = Apps_Count(Page::Play) > 0;
  return f;
}
static bool pageInRing(int i) { return model::inRing(i, ringFilter()); }

static int64_t nowMs() { return esp_timer_get_time() / 1000; }

// Volume overlay
static int64_t volume_shown_ms = 0;
static int gallery_mode = 0;  // the development gallery (CONFIG_PHOSPHOR_UI_GALLERY): 0 off, 1 on, 2 with overlays
#define VOLUME_SHOW_MS 1500

// One-line banner over the bottom of the page: first-visit hints and prompts. Cleared when the page changes.
static model::Banner banner;
static void showBanner(const char *en, uint32_t ms)
{
  banner.show(en, nowMs(), ms);
  state.dirty = true;
}
static bool bannerOn() { return banner.on(nowMs()); }

// First-visit hints: bits (bit = Page value) kept in NVS ("hints2"); POST /cmd name=hints arg=reset brings them back.
static model::Hints hints;

// The alarm and the countdown timer, and NVS "gadget": app/clock_play.
namespace cp = app::clock_play;
using Phase = app::EggTimer::Phase;

// Radio page spectrum (display side: smoothed, with falling peaks)


// "14:05", or "02:05" with the 12-hour clock chosen in settings
static std::string hhmm(const DateTime &now) { return model::hhmm(now.hour, now.minute, settings::h24()); }

// ---------------------------------------------------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------------------------------------------------

void Gadget_ClockView(const DateTime &now, model::ClockView &v)
{
  model::ClockIn in;
  in.weekday = weekday(now.year, now.month, now.day);
  in.day = now.day;
  in.month = now.month;
  in.hour = now.hour;
  in.minute = now.minute;
  in.second = now.second;
  in.h24 = settings::h24();
  in.battery = state.batt_pct >= 0 && state.batt_v > 0 ? state.batt_pct : -1;
  in.charging = state.charging;
  in.update = UpdateCheck_Newer();
  model::clockView(in, cp::alarm(), nowMs(), v);
}

const uint16_t *Gadget_ClockArt()
{
  if (theme::current() == theme::VFD || theme::current() == theme::C64) return nullptr;
  return RetroWorld_Draw() ? surface::pixels() : nullptr;
}

void Gadget_Overlays(int &volume, std::string &banner_line)
{
  // the radio page shows the volume under the station's name
  volume = model::nav().page != Page::Radio && volume_shown_ms && (esp_timer_get_time() / 1000) - volume_shown_ms < VOLUME_SHOW_MS
               ? Radio_Volume()
               : -1;
  bool full = model::nav().page == Page::App && Apps_FullScreen();  // the lamp is one color all over
  banner_line = bannerOn() && !cp::alarm().ringing() && !full ? T(banner.text()) : "";
  if (model::nav().page == Page::Settings && SettingsUi_Alert()) banner_line = SettingsUi_Alert();  // the Wi-Fi hold's question
}

void Gadget_RadioView(const DateTime &now, model::RadioView &v)
{
  static_assert(model::RadioView::BANDS == RADIO_BANDS && model::RadioView::TRACE == RADIO_TRACE, "radio view sizes");
  static_assert(model::RadioView::GROUPS >= settings::MAX_GROUPS, "radio view presets");
  static_assert((int)model::RadioIn::Play::Failed == (int)RadioState::Failed, "RadioIn::Play mirrors RadioState");
  model::RadioIn in;
  int st = std::clamp(Radio_Station(), 0, settings::stationCount() - 1);
  const RadioStation &s = settings::station(st);
  in.play = (model::RadioIn::Play)Radio_State();
  in.station = st;
  in.station_count = settings::stationCount();
  in.station_name = s.name;
  in.group = s.group;
  in.group_name = settings::group(s.group).name;
  in.groups = std::min(settings::groupCount(), model::RadioView::GROUPS);
  for (int i = 0; i < in.groups; i++) in.group_keys[i] = settings::group(i).key;
  in.time = hhmm(now);
  in.volume = volume_shown_ms && (esp_timer_get_time() / 1000) - volume_shown_ms < VOLUME_SHOW_MS ? Radio_Volume() : -1;
  if (in.play == model::RadioIn::Play::Playing) in.title = Radio_Title();
  model::radioView(in, nowMs(), v);
  // the equalizer's next frame (one step a call)
  int eq = radio_looks::eq();
  uint8_t bands[RADIO_BANDS];
  Radio_Levels(bands);
  v.companion = radio_looks::slot() != radio_looks::NO_SLOT;
  scenes::radioSpectrum(bands, v.level, v.peak);
  if (eq == radio_looks::VU) {
    float rms[2];
    Radio_Vu(rms[0], rms[1]);
    scenes::radioVu(rms, v.needle);
  } else {
    scenes::radioNeedles(v.needle);
  }
  if (eq == radio_looks::SCOPE) Radio_Trace(v.trace);
  else memset(v.trace, 0, RADIO_TRACE);
  v.eq = (model::RadioView::Eq)eq;
}

void Gadget_RadioArt(bool fresh, ui::screens::RadioArt &art)
{
  static uint16_t cells[26 * 32];
  static theme::Id last_theme = theme::VFD;
  static bool world = false;  // the backdrop is the moving world (no radio picture in the pack)
  art.picture = nullptr;
  if (theme::current() == theme::AMIGA) {
    art.picture_changed = fresh || last_theme != theme::AMIGA || world;
    if (art.picture_changed) {
      world = !RetroPicture_Draw("radio_amiga");
      if (world && !RetroWorld_Draw()) surface::clear(scenes::look().pal.bg);
    }
    art.picture = surface::pixels();
  }
  last_theme = theme::current();
  RadioBeat b = Radio_Beat();
  scenes::RadioBeat beat = { b.on, b.bpm, b.phase, b.count };
  bool playing = Radio_State() == RadioState::Playing;
  art.companion = scenes::radioCompanion(radio_looks::slot(), playing, beat, esp_timer_get_time() / 1000, cells, art.unlit,
                                         art.glow_key, art.glow)
                      ? cells
                      : nullptr;
}

static uint16_t sky[scenes::SKY_ROWS][scenes::SKY_COLS];  // the VFD's sky cells (ui/scenes/sky.h)

static int sky_force = -1;   // /cmd sky: preview a sky (Sky index), -1 = the real one
static bool sky_night = false;

static int64_t forecast_until = 0;  // tap on the weather page: the next days, for a while

static bool forecastOn()
{
  if (forecast_until && (esp_timer_get_time() / 1000) - forecast_until < 0) return true;
  forecast_until = 0;
  return false;
}

bool Gadget_ForecastOn() { return forecastOn(); }

static Sky shownSky(const WeatherNow &w) { return sky_force >= 0 ? (Sky)sky_force : w.valid ? w.sky : Sky::Unknown; }
static bool shownDay(const WeatherNow &w) { return sky_force >= 0 ? !sky_night : w.day; }

void Gadget_WeatherView(model::WeatherView &v)
{
  WeatherNow w = Weather_Get();
  model::weatherView(w, shownSky(w), shownDay(w), settings::fahrenheit(), v);
}

void Gadget_WeatherArt(bool fresh, ui::screens::WeatherArt &art)
{
  WeatherNow w = Weather_Get();
  Sky s = shownSky(w);
  bool day = shownDay(w);
  if (theme::current() == theme::VFD) {
    scenes::skyCells(sky, (model::Sky)s, day, (uint32_t)(esp_timer_get_time() / 1000));
    art.sky = &sky[0][0];
    art.sky_unlit = scenes::look().pal.faint;
    art.glow_key[0] = scenes::look().pal.lit;
    art.glow_key[1] = scenes::look().pal.hot;
    art.glow[0] = scenes::look().pal.halo;
    art.glow[1] = scenes::look().pal.hoth;
    return;
  }
  art.picture = scenes::weatherArt((model::Sky)s, day, fresh, art.picture_changed);
}


void Gadget_TimerView(model::TimerView &v) { model::timerView(cp::egg(), cp::eggLeftMs(), nowMs(), v); }

// The timer's legacy layer: the theme's picture (machines) and the rocket, redrawn only when it can have changed
// (fresh: the canvas may hold another page; a theme switch; the launch running).
const uint16_t *Gadget_TimerArt(bool fresh, bool &changed)
{
  static int last_theme = -1;
  static bool last_done = false;
  bool done = cp::egg().phase() == Phase::Done;
  uint32_t launch = done ? (uint32_t)((esp_timer_get_time() / 1000) - cp::egg().doneMs()) : 0;
  bool launching = done && launch < 4000;
  changed = fresh || theme::current() != last_theme || done != last_done || launching;
  if (changed) {
    auto id = theme::current();
    const char *pic = id == theme::C64 ? "timer_c64" : id == theme::AMIGA ? "timer_amiga" : id == theme::ATARI ? "timer_atari" : nullptr;
    if (!pic || !RetroPicture_Draw(pic)) surface::clear(scenes::look().pal.bg);
    Rocket_Draw(done, launch);
    last_theme = theme::current();
    last_done = done;
  }
  return surface::pixels();
}

// ---------------------------------------------------------------------------------------------------------------------
// Interface
// ---------------------------------------------------------------------------------------------------------------------

void Gadget_Begin(uint16_t *canvas, I2cMasterBus *bus, void (*amp)(bool))
{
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
  hints.seen = cp::savedHints();
  if (cp::hasOldHints()) {  // before the Tools page the bits counted ring positions: carry them over by page
    hints.seen |= model::Hints::migrate(cp::oldHints());
    cp::saveHints(hints.seen);
    cp::dropOldHints();
  }
  Weather_Begin();
  UpdateCheck_Begin([]() { return Radio_Active(); });  // check only; waits while the radio plays
  Motion_Begin(bus);
}

static model::AutoPage auto_page;

static void autoPage()
{
  model::Page next;
  if (auto_page.tick(nowMs(), model::nav().page, SettingsUi_CycleMin(), cp::alarm().ringing(), ringFilter(), next)) {
    model::nav().page = next;
    state.dirty = true;
  }
}

static void hintTick()
{
  static Page last = Page::Info;  // not a ring page: the first tick counts as entering the current one
  if (model::nav().page != last) {
    last = model::nav().page;
    banner.clear();
    if (const char *h = hints.enter(model::nav().page)) {
      cp::saveHints(hints.seen);
      showBanner(h, model::Hints::SHOW_MS);
    }
    state.dirty = true;
  }
  if (banner.tick(nowMs())) state.dirty = true;
}

// Night dim and the low-battery question. Both use the board's temporary dimming, so the saved brightness is never
// touched, and a manual brightness change (which ends the dimming) wins until the next night window / the next charge.
#define LOW_BATT_PROMPT_MS 8000
static app::DimRules dim_rules;  // the rules in app/display_policy.h

static app::DimRules::In dimInputs(const DateTime &now)
{
  app::DimRules::In in;
  int a, b;
  in.in_night = settings::nightWindow(settings::nightMode(), a, b) && nightInWindow(a, b, now.hour * 60 + now.minute);
  in.night_dim_pct = settings::nightDimPct();
  in.low_batt_pct = settings::lowBattPct();
  in.low_batt_dim_pct = settings::lowBattDimPct();
  in.charging = state.charging;
  in.batt_pct = state.batt_pct;
  in.batt_v = state.batt_v;
  in.uptime_ms = esp_timer_get_time() / 1000;
  in.ringing = cp::alarm().ringing();
  in.banner_on = bannerOn();
  in.display_on = board().displayOn() != 0;
  in.dim_now = board().dimLevel();
  return in;
}

static void dimTick(const DateTime &now)
{
  static int last_sec = -1;
  if (now.second == last_sec) return;
  last_sec = now.second;

  app::DimRules::Out o = dim_rules.tick(dimInputs(now));
  if (o.set_dim) board().setDim(o.dim_pct);
  if (o.ask_low_batt) {
    banner.prompt = true;
    showBanner(N_("LOW BATTERY: DIM SCREEN? TAP = YES"), LOW_BATT_PROMPT_MS);
  }
}

// The alarm (ringing) or the timer (finished) put their page on screen, until further notice.
static void takeWantedPage()
{
  cp::Wanted w = cp::takeWantedPage();
  if (w == cp::Wanted::None) return;
  model::nav().page = w == cp::Wanted::Clock ? Page::Clock : Page::Timer;
  model::nav().until_ms = 0;
}

void Gadget_Tick(const DateTime &now)
{
  settings::tick();
  hintTick();
  dimTick(now);
  SettingsUi_Tick();
  autoPage();
  cp::alarmTick(now);
  takeWantedPage();
  for (int i = 0; i < PAGE_COUNT; i++) {  // the page on screen was just hidden (web settings): back to the clock
    if (PAGES[i].page == model::nav().page && !pageInRing(i) && !cp::alarm().ringing()) {
      model::nav().page = Page::Clock;
      state.dirty = true;
    }
  }
  cp::timerTick();
  takeWantedPage();
  Apps_Tick();
  Study_Tick();
  Motion_Update();
}

bool Gadget_Draws(Page m)
{
  return m == Page::Clock || m == Page::Radio || m == Page::Weather || m == Page::Aquarium || m == Page::Snow || m == Page::Timer ||
         m == Page::Fire || m == Page::Sea || m == Page::Study || m == Page::Wave || m == Page::Lava ||
         m == Page::Hourglass || m == Page::Settings || m == Page::Tools || m == Page::Play || m == Page::App;
}

bool Gadget_IsScene(Page m)
{
  return m == Page::Aquarium || m == Page::Snow || m == Page::Fire || m == Page::Sea || m == Page::Study ||
         m == Page::Wave || m == Page::Lava || m == Page::Hourglass;
}

// One frame of the current scene, simulation and drawing as before, into the canvas (whatever buffer surface::pixels() is).
static DateTime scene_now;
static bool scene_pending = false, canvas_has_scene = false;
static uint32_t scene_raster_us = 0;

static void sceneDraw()
{
  px::cornerReset();
  std::string corner = hhmm(scene_now);
  switch (model::nav().page) {
    case Page::Aquarium: {
      WeatherNow w = Weather_Get();
      if (w.valid) corner += "  " + std::to_string(w.temp) + "°";
      Fishtank_Draw(corner.c_str());
      break;
    }
    case Page::Snow: Snowglobe_Draw(corner.c_str()); break;
    case Page::Fire: Fireplace_Draw(corner.c_str()); break;
    case Page::Sea: Seaside_Draw(corner.c_str()); break;
    case Page::Study: Study_Draw(corner.c_str()); break;
    case Page::Wave: Wave_Draw(corner.c_str()); break;
    case Page::Lava: Lava_Draw(""); break;
    case Page::Hourglass: Hourglass_Draw(""); break;
    default: break;
  }
}

void Gadget_SceneView(const DateTime &now, model::SceneView &v)
{
  // The frame itself is drawn in the page's refresh (sceneRaster); the corner text is the last frame's, which the
  // scenes set as they draw (the same minute but at the turn of one).
  scene_now = now;
  scene_pending = true;
  const px::Corner &c = px::cornerNow();
  v.corner = c.text;
  v.corner_y = c.y;
  v.corner_ink = ((c.ink >> 11) & 31) * 255 / 31 << 16 | ((c.ink >> 5) & 63) * 255 / 63 << 8 | (c.ink & 31) * 255 / 31;
  v.frame = model::nav().page != Page::Hourglass;
}

// The scene page's pixels, called from LVGL's draw (02 6.2). A whole-screen area with the screen's stride (each frame:
// the page invalidates the surface) is the frame buffer itself: the scene draws straight into it, as it drew into the
// canvas, with no copy. Any other area takes the frame from the canvas.
static void sceneRaster(void *, uint16_t *dst, int stride, int x0, int y0, int x1, int y1)
{
  int64_t t0 = esp_timer_get_time();
  uint16_t *cv = surface::pixels();
  if (scene_pending && stride == surface::W && x0 == 0 && y0 == 0 && x1 == surface::W - 1 && y1 == surface::H - 1) {
    surface::set(dst);
    sceneDraw();
    surface::set(cv);
    scene_pending = canvas_has_scene = false;
  } else {
    if (scene_pending || !canvas_has_scene) sceneDraw();
    scene_pending = false;
    canvas_has_scene = true;
    for (int y = y0; y <= y1; y++)
      memcpy(dst + (y - y0) * stride, cv + y * surface::W + x0, (x1 - x0 + 1) * sizeof(uint16_t));
  }
  scene_raster_us += (uint32_t)(esp_timer_get_time() - t0);
}

uint32_t Gadget_TakeSceneUs()
{
  uint32_t us = scene_raster_us;
  scene_raster_us = 0;
  return us;
}

ui::screens::SceneArt Gadget_SceneArt() { return { sceneRaster, nullptr }; }

static uint32_t frameMsBase(Page m);
int Gadget_Gallery() { return gallery_mode; }

uint32_t Gadget_FrameMs(Page m)
{
  uint32_t ms = frameMsBase(m);
  if (banner.pending() && (!ms || ms > 100)) ms = 100;  // so the banner leaves on time
  return ms;
}

static uint32_t frameMsBase(Page m)
{
  if (volume_shown_ms && (esp_timer_get_time() / 1000) - volume_shown_ms < VOLUME_SHOW_MS + 100) return 100;
  switch (m) {
    case Page::Clock: return theme::current() == theme::C64 ? 50 : cp::alarm().ringing() ? 150 : 500;
    case Page::Radio: return 50;
    case Page::Weather: return 60;
    case Page::Aquarium: return 50;
    case Page::Snow:
    case Page::Fire:
    case Page::Sea:
    case Page::Study:
    case Page::Wave:
    case Page::Lava:
    case Page::Hourglass: return 50;
    case Page::Timer: return cp::egg().phase() == Phase::Running || cp::egg().phase() == Phase::Done ? 60 : 400;
    case Page::Settings: return SettingsUi_Busy() ? 150 : 1000;
    case Page::App: return Apps_FrameMs();
    default: return 0;
  }
}

static void goPage(int dir)
{
  model::nav().page = model::step(model::nav().page, dir, ringFilter());
  model::nav().until_ms = 0;
  state.dirty = true;
}

static void changeVolume(int delta)
{
  Radio_SetVolume(Radio_Volume() + delta);
  cp::saveVolume();
  volume_shown_ms = (esp_timer_get_time() / 1000);
  if (!Radio_Active()) Radio_Beep(880, 60);  // something to hear the new level by
  state.dirty = true;
}

// The pages' taps and holds: what they ask for comes from model/intents.h.
static void radioHold(int x, int y)
{
  switch (model::radioHold(x, y)) {
    case model::RadioHold::NextEq: radio_looks::nextEq(); break;
    case model::RadioHold::NextSlot: radio_looks::nextSlot(); break;  // the empty slot brings the dancers back
    case model::RadioHold::None: break;
  }
}

static void tapClock(int x, int y)
{
  switch (model::clockTap(x, y)) {
    case model::ClockTap::AlarmToggle: cp::alarm().on = !cp::alarm().on; break;
    case model::ClockTap::HourUp:
      cp::alarm().hour = (cp::alarm().hour + 1) % 24;
      cp::alarm().on = true;
      break;
    case model::ClockTap::MinuteUp:
      cp::alarm().minute = (cp::alarm().minute + 5) % 60;
      cp::alarm().on = true;
      break;
    case model::ClockTap::None: return;
  }
  cp::saveAlarm();
  Radio_Beep(cp::alarm().on ? 1046 : 523, 60);
}

static uint8_t stationGroup(int i) { return settings::station(i).group; }

static void tapRadio(int x, int y)
{
  model::RadioTap t = model::radioTap(x, y, settings::groupCount());
  if (t.kind == model::RadioTap::Kind::None) return;
  if (t.kind == model::RadioTap::Kind::Group) {
    int n = settings::stationCount();
    int cur = std::clamp(Radio_Station(), 0, n - 1);
    int pick = model::presetStation(t.group, cur, n, Radio_On(), stationGroup);
    if (pick >= 0) Radio_Play(pick);
  } else {
    Radio_Toggle();
  }
  cp::saveStation();
}

static void tapTimer(int x, int y)
{
  model::TimerTap t = model::timerTap(x, y);
  if (t.kind == model::TimerTap::Kind::StartPause) {
    cp::timerStartPause();
    return;
  }
  if (t.kind == model::TimerTap::Kind::Reset) cp::eggSet(0);
  else cp::eggAddMinutes(t.minutes);
  Radio_Beep(1046, 30);
}

bool Gadget_TouchDown(int x, int y)
{
  if (model::nav().page != Page::App || cp::alarm().ringing() || cp::egg().phase() == Phase::Done || (banner.prompt && bannerOn())) return false;
  if (!Apps_TouchDown(x, y)) return false;
  auto_page.touched(nowMs());
  state.dirty = true;
  return true;
}

void Gadget_Gesture(Gesture g, int x, int y)
{
  auto_page.touched(nowMs());
  model::RouteIn in;
  in.page = model::nav().page;
  in.prompt_on = banner.prompt && bannerOn();
  in.ringing = cp::alarm().ringing();
  in.timer_done = cp::egg().phase() == Phase::Done;
  in.app_open = model::nav().page == Page::App;
  in.app_declined = false;
  in.volume = Radio_Volume();
  int arg = 0;
  model::Route r = model::route((model::Gesture)g, in, arg);
  if (r == model::Route::ToApp) {
    if (Apps_Gesture(g, x, y)) {  // an open app owns taps, holds and its own swipes
      state.dirty = true;
      return;
    }
    in.app_declined = true;
    r = model::route((model::Gesture)g, in, arg);
  }
  switch (r) {
    case model::Route::AcceptPrompt:  // yes to "dim the screen?"
      banner.prompt = false;
      banner.clear();
      board().setDim(dim_rules.acceptLowBatt(settings::lowBattDimPct()));
      state.dirty = true;
      return;
    case model::Route::StopAlarm: cp::stopAlarm(); return;
    case model::Route::SilenceTimer:  // any touch silences the egg timer
      cp::eggSilence();
      state.dirty = true;
      return;
    case model::Route::ToApp: return;  // not reached: route() gives ToApp only before the app declined
    case model::Route::NextPage: goPage(1); return;
    case model::Route::PrevPage: goPage(-1); return;
    case model::Route::SettingsStep: SettingsUi_Step(arg); break;
    case model::Route::Volume: changeVolume(arg); return;
    case model::Route::PageHold:
      if (model::nav().page == Page::Clock) {
        cp::alarm().on = !cp::alarm().on;
        cp::saveAlarm();
        Radio_Beep(cp::alarm().on ? 1046 : 523, 60);
      } else if (model::nav().page == Page::Timer) {
        cp::timerReset();
      } else if (model::nav().page == Page::Study) {
        Study_Reset();
      } else if (model::nav().page == Page::Hourglass) {
        Hourglass_Reset();
      } else if (model::nav().page == Page::Snow) {
        Snowglobe_Hold();
      } else if (model::nav().page == Page::Aquarium) {
        Fishtank_Hold();
      } else if (model::nav().page == Page::Fire) {
        Fireplace_Hold();
      } else if (model::nav().page == Page::Sea) {
        Seaside_Hold();
      } else if (model::nav().page == Page::Wave) {
        Wave_Hold();
      } else if (model::nav().page == Page::Radio) {
        radioHold(x, y);
      } else if (model::nav().page == Page::Settings) {
        SettingsUi_Hold();
      }
      break;
    case model::Route::PageTap:
      switch (model::nav().page) {
        case Page::Clock: tapClock(x, y); break;
        case Page::Radio: tapRadio(x, y); break;
        case Page::Weather:  // the next days for 12 s; a second tap goes back
          forecast_until = forecast_until && (esp_timer_get_time() / 1000) - forecast_until < 0 ? 0 : (esp_timer_get_time() / 1000) + 12000;
          break;
        case Page::Aquarium: Fishtank_Feed(x); break;
        case Page::Snow: Snowglobe_Tap(x, y); break;
        case Page::Fire: Fireplace_Tap(x, y); break;
        case Page::Sea: Seaside_Tap(x, y); break;
        case Page::Study: Study_Tap(); break;
        case Page::Wave: Wave_Tap(x); break;
        case Page::Lava: Lava_Tap(); break;
        case Page::Hourglass: Hourglass_Tap(); break;
        case Page::Timer: tapTimer(x, y); break;
        case Page::Settings: SettingsUi_Tap(x, y); break;
        case Page::Tools:
        case Page::Play: Apps_TapMenu(model::nav().page, x, y); break;
        default:
          if (!Gadget_Draws(model::nav().page)) {  // message, info, image: back home
            model::nav().page = Page::Clock;
          }
          break;
      }
      break;
  }
  state.dirty = true;
}

std::string Gadget_Command(const std::string &name, const std::string &arg)
{
  if (name == "hints") {  // "reset": every first-visit hint shows again
    if (arg == "reset") {
      hints.seen = 0;
      cp::saveHints(0);
    }
    return "{\"hints_seen\":" + std::to_string(hints.seen) + "}";
  }
  if (name == "app") {  // open an app by key (level | coin | breathe | score | lamp), "close" or empty = back to its menu
    if (arg == "close" || !arg.length()) Apps_Close();
    else if (!Apps_Open(arg.c_str())) return "{\"error\":\"unknown app\"}";
    return "{\"ok\":true}";
  }
  if (name == "radiotest") {  // settings page: play a stream before adding it
    if (arg.starts_with("http")) Radio_PlayUrl(arg.c_str());
    else Radio_Stop();
    state.dirty = true;
    return "ok";
  }
  if (name == "radio") {
    if (arg == "stop") {
      Radio_Stop();
    } else if (arg == "toggle") {
      Radio_Toggle();
    } else if (arg == "next") {
      Radio_Play((Radio_Station() + 1) % settings::stationCount());
    } else if (arg.length()) {
      Radio_Play(std::clamp<long>(atol(arg.c_str()), 0, settings::stationCount() - 1));
    }
    cp::saveStation();
#if CONFIG_PHOSPHOR_UI_GALLERY
  } else if (name == "gallery") {
    gallery_mode = arg == "on" ? 1 : arg == "overlays" ? 2 : 0;
    model::nav().page = Page::Clock;
    state.dirty = true;
#endif
  } else if (name == "vol") {
    if (arg.length()) {
      Radio_SetVolume(atol(arg.c_str()));
      cp::saveVolume();
      volume_shown_ms = (esp_timer_get_time() / 1000);
    }
  } else if (name == "alarm") {
    if (arg == "on" || arg == "off") {
      cp::alarm().on = arg == "on";
    } else if (size_t colon = arg.find(':'); colon != std::string::npos && colon > 0) {
      cp::alarm().hour = std::clamp<long>(atol(arg.c_str()), 0, 23);
      cp::alarm().minute = std::clamp<long>(atol(arg.c_str() + colon + 1), 0, 59);
      cp::alarm().on = true;
    } else if (arg == "ring") {
      cp::startAlarm();
      takeWantedPage();
    } else if (arg == "stop") {
      cp::stopAlarm();
    }
    cp::saveAlarm();
  } else if (name == "timer") {
    if (arg == "start") {
      cp::timerStartPause();
    } else if (arg == "reset") {
      cp::timerReset();
    } else if (arg.starts_with("+") || arg.starts_with("-")) {
      cp::eggAddMinutes(atol(arg.c_str()));  // minutes
    } else if (arg.length()) {
      cp::eggSet(atol(arg.c_str()));  // seconds
    }
  } else if (name == "theme") {
    // the whole look: vfd | c64 | amiga | atari (or 0..3), empty = next; "natural" / "themed" = scene colors
    if (arg == "natural" || arg == "themed") {
      theme::setNaturalScenes(arg == "natural");
    } else {
      theme::Id t = arg.length() ? theme::fromName(arg) : (theme::Id)((theme::current() + 1) % theme::COUNT);
      if (t < theme::COUNT) theme::set(t);
    }
  } else if (name == "menu") {
    // settings page at item N (help page after a dot: "8.3"), for screenshots
    size_t dot = arg.find('.');
    SettingsUi_Select(atol(arg.c_str()), dot != std::string::npos && dot > 0 ? atol(arg.c_str() + dot + 1) : 0);
    model::nav().page = Page::Settings;
  } else if (name == "snow") {
    // snow page: "globe" toggles the snow globe; "auto" | "on" | "off" = holiday lights; "sleigh" | "star" = now
    if (arg == "globe") Snowglobe_Hold();
    else if (arg == "sleigh" || arg == "star" || arg == "deer") Snowglobe_Show(arg.c_str());
    else if (arg == "auto" || arg == "on" || arg == "off") SettingsUi_SetHolidays(arg == "auto" ? 0 : arg == "on" ? 1 : 2);
    model::nav().page = Page::Snow;
  } else if (name == "radioface") {
    // radio page looks: "eq" | "comp" = next equalizer / companion, "eq<n>" | "comp<n>" = that one
    radio_looks::command(arg);
    model::nav().page = Page::Radio;
  } else if (name == "sky") {
    // preview: Sky index (1 clear .. 9 storm), "n" after it for night; empty or -1 = the real sky
    sky_force = arg.length() ? std::clamp<long>(atol(arg.c_str()), -1, 9) : -1;
    sky_night = arg.ends_with("n");
  } else if (name != "state") {
    return std::string();
  }
  state.dirty = true;
  static const char *const RS[] = { "off", "connecting", "playing", "failed" };
  std::string title = Radio_Title();
  str::replaceAll(title, "\\", "");
  str::replaceAll(title, "\"", "'");
  float ax, ay, az;
  Motion_Raw(ax, ay, az);
  char json[720];
  snprintf(json, sizeof(json),
           "{\"theme\":\"%s\",\"natural_scenes\":%s,\"radio\":\"%s\",\"station\":%d,\"station_name\":\"%s\",\"title\":\"%s\",\"volume\":%d,"
           "\"alarm\":\"%02d:%02d\",\"alarm_on\":%s,\"ringing\":%s,\"timer\":\"%s\",\"timer_state\":%d,\"accel\":[%.2f,%.2f,%.2f],%s}",
           theme::def().key, theme::naturalScenes() ? "true" : "false", RS[(int)Radio_State()], Radio_Station(), settings::station(Radio_Station()).name.c_str(), title.c_str(), Radio_Volume(), cp::alarm().hour,
           cp::alarm().minute, cp::alarm().on ? "true" : "false", cp::alarm().ringing() ? "true" : "false", model::mss((cp::eggLeftMs() + 999) / 1000).c_str(), (int)cp::egg().phase(), ax, ay, az, radio_looks::status().c_str());
  return json;
}

// The i-th listed page (see Gadget.h) as an index into PAGES, -1 past the end.
static int listedPage(int i)
{
  for (int k = 0; k < PAGE_COUNT; k++) {
    if (model::listed(k, ringFilter()) && i-- == 0) return k;
  }
  return -1;
}

int Gadget_PageCount()
{
  int n = 0;
  for (int k = 0; k < PAGE_COUNT; k++) n += model::listed(k, ringFilter());
  return n;
}

const char *Gadget_PageName(int i)
{
  int k = listedPage(i);
  return k < 0 ? "" : T(PAGES[k].en);
}

bool Gadget_PageCanHide(int i)
{
  int k = listedPage(i);
  return k >= 0 && PAGES[k].can_hide;
}

bool Gadget_PageShown(int i)
{
  int k = listedPage(i);
  return k >= 0 && !(PAGES[k].can_hide && settings::pageHidden(PAGES[k].key));
}

void Gadget_PageSetShown(int i, bool shown)
{
  int k = listedPage(i);
  if (k < 0 || !PAGES[k].can_hide) return;
  std::string list;
  for (int j = 0; j < PAGE_COUNT; j++) {
    bool hidden = PAGES[j].can_hide && settings::pageHidden(PAGES[j].key);
    if (j == k) hidden = !shown;
    if (!hidden) continue;
    if (list.length()) list += ",";
    list += PAGES[j].key;
  }
  std::string err;
  if (!settings::apply("hide=" + list + "\n", err)) ESP_LOGW("settings", "%s", err.c_str());
  state.dirty = true;
}

NightInputs Gadget_NightInputs(const DateTime &now)
{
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

bool Gadget_ButtonPressed()
{
  if (cp::eggSilence()) {
    state.dirty = true;
    return true;
  }
  if (!cp::alarm().ringing()) return false;
  cp::stopAlarm();
  return true;
}

#endif
