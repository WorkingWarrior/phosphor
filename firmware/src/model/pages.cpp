#ifdef BOARD_TOUCH349

// The pages on the device (from Gadget.cpp, GUI refactor stage 4): the ring and its visibility, the auto page, the
// first-visit hints and the banner, night and low-battery dimming, the volume overlay, what a touch, a button or a /cmd
// does on each page, and the inputs of each page's view. The rules are ui_model.cpp's and intents.cpp's (host-tested),
// the views views.cpp's; the screens and the pictures are ui/'s. Device state comes through model::host().

#include "ui_model.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include "sdkconfig.h"
#include "host.h"
#include "intents.h"
#include "settings_menu.h"
#include "views.h"
#include "../core/Str.h"
#include "../app/NightPolicy.h"
#include "../app/clock_play.h"
#include "../app/display_policy.h"
#include "../app/lang/Lang.h"
#include "../app/motion/Motion.h"
#include "../app/radio/Radio.h"
#include "../app/radio/RadioLooks.h"
#include "../app/settings/Settings.h"
#include "../app/weather/Weather.h"

namespace model {

namespace {
const Host *host_table = nullptr;
}  // namespace

void setHost(const Host &h) { host_table = &h; }
const Host &host() { return *host_table; }

namespace pages {
namespace {

// ---------------------------------------------------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------------------------------------------------

RingFilter ringFilter()
{
  RingFilter f;
  for (int i = 0; i < PAGE_COUNT; i++) {
    if (PAGES[i].can_hide && settings::pageHidden(PAGES[i].key)) f.hidden |= 1u << i;
  }
  f.tools_listed = apps::count(Page::Tools) > 0;
  f.play_listed = apps::count(Page::Play) > 0;
  return f;
}
bool pageInRing(int i) { return inRing(i, ringFilter()); }

int64_t nowMs() { return host().now_ms(); }

// Volume overlay
int64_t volume_shown_ms = 0;
int gallery_mode = 0;  // the development gallery (CONFIG_PHOSPHOR_UI_GALLERY): 0 off, 1 on, 2 with overlays
constexpr int VOLUME_SHOW_MS = 1500;

// One-line banner over the bottom of the page: first-visit hints and prompts. Cleared when the page changes.
Banner banner;
void showBanner(const char *en, uint32_t ms)
{
  banner.show(en, nowMs(), ms);
  host().changed();
}
bool bannerOn() { return banner.on(nowMs()); }

// First-visit hints: bits (bit = Page value) kept in NVS ("hints2"); POST /cmd name=hints arg=reset brings them back.
Hints hints;

// The alarm and the countdown timer, and NVS "gadget": app/clock_play.
namespace cp = app::clock_play;
using Phase = app::EggTimer::Phase;

// "14:05", or "02:05" with the 12-hour clock chosen in settings
std::string hhmmNow(const Time &now) { return hhmm(now.hour, now.minute, settings::h24()); }

int sky_force = -1;  // /cmd sky: preview a sky (Sky index), -1 = the real one
bool sky_night = false;

int64_t forecast_until = 0;  // tap on the weather page: the next days, for a while

::Sky shownSky(const WeatherNow &w) { return sky_force >= 0 ? (::Sky)sky_force : w.valid ? w.sky : ::Sky::Unknown; }
bool shownDay(const WeatherNow &w) { return sky_force >= 0 ? !sky_night : w.day; }

AutoPage auto_page;

void autoPage()
{
  Page next;
  if (auto_page.tick(nowMs(), nav().page, settings_menu::cycleMin(), cp::alarm().ringing(), ringFilter(), next)) {
    nav().page = next;
    host().changed();
  }
}

void hintTick()
{
  static Page last = Page::Info;  // not a ring page: the first tick counts as entering the current one
  if (nav().page != last) {
    last = nav().page;
    banner.clear();
    if (const char *h = hints.enter(nav().page)) {
      cp::saveHints(hints.seen);
      showBanner(h, Hints::SHOW_MS);
    }
    host().changed();
  }
  if (banner.tick(nowMs())) host().changed();
}

// Night dim and the low-battery question. Both use the board's temporary dimming, so the saved brightness is never
// touched, and a manual brightness change (which ends the dimming) wins until the next night window / the next charge.
constexpr uint32_t LOW_BATT_PROMPT_MS = 8000;
app::DimRules dim_rules;  // the rules in app/display_policy.h

app::DimRules::In dimInputs(const Time &now)
{
  app::DimRules::In in;
  int a, b;
  in.in_night = settings::nightWindow(settings::nightMode(), a, b) && nightInWindow(a, b, now.hour * 60 + now.minute);
  in.night_dim_pct = settings::nightDimPct();
  in.low_batt_pct = settings::lowBattPct();
  in.low_batt_dim_pct = settings::lowBattDimPct();
  host().battery(in.batt_pct, in.batt_v, in.charging);
  in.uptime_ms = nowMs();
  in.ringing = cp::alarm().ringing();
  in.banner_on = bannerOn();
  in.display_on = host().display_on() != 0;
  in.dim_now = host().dim_level();
  return in;
}

void dimTick(const Time &now)
{
  static int last_sec = -1;
  if (now.second == last_sec) return;
  last_sec = now.second;

  app::DimRules::Out o = dim_rules.tick(dimInputs(now));
  if (o.set_dim) host().set_dim(o.dim_pct);
  if (o.ask_low_batt) {
    banner.prompt = true;
    showBanner(N_("LOW BATTERY: DIM SCREEN? TAP = YES"), LOW_BATT_PROMPT_MS);
  }
}

// The alarm (ringing) or the timer (finished) put their page on screen, until further notice.
void takeWantedPage()
{
  cp::Wanted w = cp::takeWantedPage();
  if (w == cp::Wanted::None) return;
  nav().page = w == cp::Wanted::Clock ? Page::Clock : Page::Timer;
  nav().until_ms = 0;
}

uint32_t frameMsBase(Page m)
{
  if (volume_shown_ms && nowMs() - volume_shown_ms < VOLUME_SHOW_MS + 100) return 100;
  switch (m) {
    case Page::Clock: {
      uint32_t themed = host().clock_frame_ms();
      return themed ? themed : cp::alarm().ringing() ? 150 : 500;
    }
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
    case Page::Settings: return settings_menu::busy() ? 150 : 1000;
    case Page::App: return apps::frameMs();
    default: return 0;
  }
}

void goPage(int dir)
{
  nav().page = step(nav().page, dir, ringFilter());
  nav().until_ms = 0;
  host().changed();
}

void changeVolume(int delta)
{
  Radio_SetVolume(Radio_Volume() + delta);
  cp::saveVolume();
  volume_shown_ms = nowMs();
  if (!Radio_Active()) Radio_Beep(880, 60);  // something to hear the new level by
  host().changed();
}

// The pages' taps and holds: what they ask for comes from intents.h.
void radioHold(int x, int y)
{
  switch (model::radioHold(x, y)) {
    case RadioHold::NextEq: radio_looks::nextEq(); break;
    case RadioHold::NextSlot: radio_looks::nextSlot(); break;  // the empty slot brings the dancers back
    case RadioHold::None: break;
  }
}

void tapClock(int x, int y)
{
  switch (clockTap(x, y)) {
    case ClockTap::AlarmToggle: cp::alarm().on = !cp::alarm().on; break;
    case ClockTap::HourUp:
      cp::alarm().hour = (cp::alarm().hour + 1) % 24;
      cp::alarm().on = true;
      break;
    case ClockTap::MinuteUp:
      cp::alarm().minute = (cp::alarm().minute + 5) % 60;
      cp::alarm().on = true;
      break;
    case ClockTap::None: return;
  }
  cp::saveAlarm();
  Radio_Beep(cp::alarm().on ? 1046 : 523, 60);
}

uint8_t stationGroup(int i) { return settings::station(i).group; }

void tapRadio(int x, int y)
{
  RadioTap t = radioTap(x, y, settings::groupCount());
  if (t.kind == RadioTap::Kind::None) return;
  if (t.kind == RadioTap::Kind::Group) {
    int n = settings::stationCount();
    int cur = std::clamp(Radio_Station(), 0, n - 1);
    int pick = presetStation(t.group, cur, n, Radio_On(), stationGroup);
    if (pick >= 0) Radio_Play(pick);
  } else {
    Radio_Toggle();
  }
  cp::saveStation();
}

void tapTimer(int x, int y)
{
  TimerTap t = timerTap(x, y);
  if (t.kind == TimerTap::Kind::StartPause) {
    cp::timerStartPause();
    return;
  }
  if (t.kind == TimerTap::Kind::Reset) cp::eggSet(0);
  else cp::eggAddMinutes(t.minutes);
  Radio_Beep(1046, 30);
}

bool forecastShown()
{
  if (forecast_until && nowMs() - forecast_until < 0) return true;
  forecast_until = 0;
  return false;
}

// The i-th listed page (see listedCount) as an index into PAGES, -1 past the end.
int listedPage(int i)
{
  for (int k = 0; k < PAGE_COUNT; k++) {
    if (listed(k, ringFilter()) && i-- == 0) return k;
  }
  return -1;
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------------------------------------------------

void clockView(const Time &now, ClockView &v)
{
  ClockIn in;
  in.weekday = now.weekday;
  in.day = now.day;
  in.month = now.month;
  in.hour = now.hour;
  in.minute = now.minute;
  in.second = now.second;
  in.h24 = settings::h24();
  int pct;
  float volts;
  bool charging;
  host().battery(pct, volts, charging);
  in.battery = pct >= 0 && volts > 0 ? pct : -1;
  in.charging = charging;
  in.update = host().update_newer();
  model::clockView(in, cp::alarm(), nowMs(), v);
}

void overlays(int &volume, std::string &banner_line)
{
  // the radio page shows the volume under the station's name
  volume = nav().page != Page::Radio && volume_shown_ms && nowMs() - volume_shown_ms < VOLUME_SHOW_MS ? Radio_Volume() : -1;
  bool full = nav().page == Page::App && apps::fullScreen();  // the lamp is one color all over
  banner_line = bannerOn() && !cp::alarm().ringing() && !full ? T(banner.text()) : "";
  if (nav().page == Page::Settings && settings_menu::alert()) banner_line = settings_menu::alert();  // the Wi-Fi hold's question
}

void radioView(const Time &now, RadioView &v)
{
  static_assert(RadioView::BANDS == RADIO_BANDS && RadioView::TRACE == RADIO_TRACE, "radio view sizes");
  static_assert(RadioView::GROUPS >= settings::MAX_GROUPS, "radio view presets");
  static_assert((int)RadioIn::Play::Failed == (int)RadioState::Failed, "RadioIn::Play mirrors RadioState");
  RadioIn in;
  int st = std::clamp(Radio_Station(), 0, settings::stationCount() - 1);
  const RadioStation &s = settings::station(st);
  in.play = (RadioIn::Play)Radio_State();
  in.station = st;
  in.station_count = settings::stationCount();
  in.station_name = s.name;
  in.group = s.group;
  in.group_name = settings::group(s.group).name;
  in.groups = std::min(settings::groupCount(), RadioView::GROUPS);
  for (int i = 0; i < in.groups; i++) in.group_keys[i] = settings::group(i).key;
  in.time = hhmmNow(now);
  in.volume = volume_shown_ms && nowMs() - volume_shown_ms < VOLUME_SHOW_MS ? Radio_Volume() : -1;
  if (in.play == RadioIn::Play::Playing) in.title = Radio_Title();
  model::radioView(in, nowMs(), v);
  int eq = radio_looks::eq();
  v.companion = radio_looks::slot() != radio_looks::NO_SLOT;
  if (eq == radio_looks::SCOPE) Radio_Trace(v.trace);
  else memset(v.trace, 0, RADIO_TRACE);
  v.eq = (RadioView::Eq)eq;
}

void radioEq(RadioEqIn &in)
{
  static_assert(RadioEqIn::BANDS == RADIO_BANDS, "radio bands");
  Radio_Levels(in.bands);
  in.vu = radio_looks::eq() == radio_looks::VU;
  if (in.vu) Radio_Vu(in.rms[0], in.rms[1]);
}

RadioArtIn radioArt()
{
  RadioBeat b = Radio_Beat();
  RadioArtIn a;
  a.slot = radio_looks::slot();
  a.playing = Radio_State() == RadioState::Playing;
  a.beat_on = b.on;
  a.bpm = b.bpm;
  a.phase = b.phase;
  a.beats = b.count;
  return a;
}

bool forecastOn() { return forecastShown(); }

void weatherView(WeatherView &v)
{
  WeatherNow w = Weather_Get();
  model::weatherView(w, shownSky(w), shownDay(w), settings::fahrenheit(), v);
}

void weatherSky(Sky &sky, bool &day)
{
  WeatherNow w = Weather_Get();
  sky = (Sky)shownSky(w);
  day = shownDay(w);
}

void timerView(TimerView &v) { model::timerView(cp::egg(), cp::eggLeftMs(), nowMs(), v); }

bool timerDone(uint32_t &launch_ms)
{
  bool done = cp::egg().phase() == Phase::Done;
  launch_ms = done ? (uint32_t)(nowMs() - cp::egg().doneMs()) : 0;
  return done;
}

std::string sceneCorner(const Time &now)
{
  std::string corner = hhmmNow(now);
  if (nav().page == Page::Aquarium) {
    WeatherNow w = Weather_Get();
    if (w.valid) corner += "  " + std::to_string(w.temp) + "°";
  }
  return corner;
}

// ---------------------------------------------------------------------------------------------------------------------
// Interface
// ---------------------------------------------------------------------------------------------------------------------

void begin()
{
  hints.seen = cp::savedHints();
  if (cp::hasOldHints()) {  // before the Tools page the bits counted ring positions: carry them over by page
    hints.seen |= Hints::migrate(cp::oldHints());
    cp::saveHints(hints.seen);
    cp::dropOldHints();
  }
}

void tick(const Time &now)
{
  settings::tick();
  hintTick();
  dimTick(now);
  settings_menu::tick();
  autoPage();
  cp::alarmTick(now.year, now.month, now.day, now.hour, now.minute);
  takeWantedPage();
  for (int i = 0; i < PAGE_COUNT; i++) {  // the page on screen was just hidden (web settings): back to the clock
    if (PAGES[i].page == nav().page && !pageInRing(i) && !cp::alarm().ringing()) {
      nav().page = Page::Clock;
      host().changed();
    }
  }
  cp::timerTick();
  takeWantedPage();
  apps::tick();
  host().scene_tick();
  Motion_Update();
}

bool draws(Page m)
{
  return m == Page::Clock || m == Page::Radio || m == Page::Weather || m == Page::Aquarium || m == Page::Snow || m == Page::Timer ||
         m == Page::Fire || m == Page::Sea || m == Page::Study || m == Page::Wave || m == Page::Lava ||
         m == Page::Hourglass || m == Page::Settings || m == Page::Tools || m == Page::Play || m == Page::App;
}

bool isScene(Page m)
{
  return m == Page::Aquarium || m == Page::Snow || m == Page::Fire || m == Page::Sea || m == Page::Study ||
         m == Page::Wave || m == Page::Lava || m == Page::Hourglass;
}

int gallery() { return gallery_mode; }

uint32_t frameMs(Page m)
{
  uint32_t ms = frameMsBase(m);
  if (banner.pending() && (!ms || ms > 100)) ms = 100;  // so the banner leaves on time
  return ms;
}

bool touchDown(int x, int y)
{
  if (nav().page != Page::App || cp::alarm().ringing() || cp::egg().phase() == Phase::Done || (banner.prompt && bannerOn())) return false;
  if (!apps::touchDown(x, y)) return false;
  auto_page.touched(nowMs());
  host().changed();
  return true;
}

void gesture(Gesture g, int x, int y)
{
  auto_page.touched(nowMs());
  RouteIn in;
  in.page = nav().page;
  in.prompt_on = banner.prompt && bannerOn();
  in.ringing = cp::alarm().ringing();
  in.timer_done = cp::egg().phase() == Phase::Done;
  in.app_open = nav().page == Page::App;
  in.app_declined = false;
  in.volume = Radio_Volume();
  int arg = 0;
  Route r = route(g, in, arg);
  if (r == Route::ToApp) {
    if (apps::gesture(g, x, y)) {  // an open app owns taps, holds and its own swipes
      host().changed();
      return;
    }
    in.app_declined = true;
    r = route(g, in, arg);
  }
  Page page = nav().page;
  switch (r) {
    case Route::AcceptPrompt:  // yes to "dim the screen?"
      banner.prompt = false;
      banner.clear();
      host().set_dim(dim_rules.acceptLowBatt(settings::lowBattDimPct()));
      host().changed();
      return;
    case Route::StopAlarm: cp::stopAlarm(); return;
    case Route::SilenceTimer:  // any touch silences the egg timer
      cp::eggSilence();
      host().changed();
      return;
    case Route::ToApp: return;  // not reached: route() gives ToApp only before the app declined
    case Route::NextPage: goPage(1); return;
    case Route::PrevPage: goPage(-1); return;
    case Route::SettingsStep: settings_menu::step(arg); break;
    case Route::Volume: changeVolume(arg); return;
    case Route::PageHold:
      if (page == Page::Clock) {
        cp::alarm().on = !cp::alarm().on;
        cp::saveAlarm();
        Radio_Beep(cp::alarm().on ? 1046 : 523, 60);
      } else if (page == Page::Timer) {
        cp::timerReset();
      } else if (page == Page::Study || page == Page::Hourglass || page == Page::Snow || page == Page::Aquarium ||
                 page == Page::Fire || page == Page::Sea || page == Page::Wave) {
        host().scene_hold(page);
      } else if (page == Page::Radio) {
        radioHold(x, y);
      } else if (page == Page::Settings) {
        settings_menu::hold();
      }
      break;
    case Route::PageTap:
      switch (page) {
        case Page::Clock: tapClock(x, y); break;
        case Page::Radio: tapRadio(x, y); break;
        case Page::Weather:  // the next days for 12 s; a second tap goes back
          forecast_until = forecast_until && nowMs() - forecast_until < 0 ? 0 : nowMs() + 12000;
          break;
        case Page::Aquarium:
        case Page::Snow:
        case Page::Fire:
        case Page::Sea:
        case Page::Study:
        case Page::Wave:
        case Page::Lava:
        case Page::Hourglass: host().scene_tap(page, x, y); break;
        case Page::Timer: tapTimer(x, y); break;
        case Page::Settings: settings_menu::tap(x, y); break;
        case Page::Tools:
        case Page::Play: apps::tapMenu(page, x, y); break;
        default:
          if (!draws(page)) {  // message, info, image: back home
            nav().page = Page::Clock;
          }
          break;
      }
      break;
  }
  host().changed();
}

std::string command(const std::string &name, const std::string &arg)
{
  if (name == "hints") {  // "reset": every first-visit hint shows again
    if (arg == "reset") {
      hints.seen = 0;
      cp::saveHints(0);
    }
    return "{\"hints_seen\":" + std::to_string(hints.seen) + "}";
  }
  if (name == "app") {  // open an app by key (level | coin | breathe | score | lamp), "close" or empty = back to its menu
    if (arg == "close" || !arg.length()) apps::close();
    else if (!apps::open(arg.c_str())) return "{\"error\":\"unknown app\"}";
    return "{\"ok\":true}";
  }
  if (name == "radiotest") {  // settings page: play a stream before adding it
    if (arg.starts_with("http")) Radio_PlayUrl(arg.c_str());
    else Radio_Stop();
    host().changed();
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
    nav().page = Page::Clock;
    host().changed();
#endif
  } else if (name == "vol") {
    if (arg.length()) {
      Radio_SetVolume(atol(arg.c_str()));
      cp::saveVolume();
      volume_shown_ms = nowMs();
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
      host().set_natural_scenes(arg == "natural");
    } else if (arg.length()) {
      host().theme_set(arg);
    } else {
      host().theme_step(1);
    }
  } else if (name == "menu") {
    // settings page at item N (help page after a dot: "8.3"), for screenshots
    size_t dot = arg.find('.');
    settings_menu::select(atol(arg.c_str()), dot != std::string::npos && dot > 0 ? atol(arg.c_str() + dot + 1) : 0);
    nav().page = Page::Settings;
  } else if (name == "snow") {
    // snow page: "globe" toggles the snow globe; "auto" | "on" | "off" = holiday lights; "sleigh" | "star" = now
    if (arg == "globe" || arg == "sleigh" || arg == "star" || arg == "deer") host().snow(arg.c_str());
    else if (arg == "auto" || arg == "on" || arg == "off") settings_menu::setHolidays(arg == "auto" ? 0 : arg == "on" ? 1 : 2);
    nav().page = Page::Snow;
  } else if (name == "radioface") {
    // radio page looks: "eq" | "comp" = next equalizer / companion, "eq<n>" | "comp<n>" = that one
    radio_looks::command(arg);
    nav().page = Page::Radio;
  } else if (name == "sky") {
    // preview: Sky index (1 clear .. 9 storm), "n" after it for night; empty or -1 = the real sky
    sky_force = arg.length() ? std::clamp<long>(atol(arg.c_str()), -1, 9) : -1;
    sky_night = arg.ends_with("n");
  } else if (name != "state") {
    return std::string();
  }
  host().changed();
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
           host().theme_key(), host().natural_scenes() ? "true" : "false", RS[(int)Radio_State()], Radio_Station(), settings::station(Radio_Station()).name.c_str(), title.c_str(), Radio_Volume(), cp::alarm().hour,
           cp::alarm().minute, cp::alarm().on ? "true" : "false", cp::alarm().ringing() ? "true" : "false", mss((cp::eggLeftMs() + 999) / 1000).c_str(), (int)cp::egg().phase(), ax, ay, az, radio_looks::status().c_str());
  return json;
}

int listedCount()
{
  int n = 0;
  for (int k = 0; k < PAGE_COUNT; k++) n += listed(k, ringFilter());
  return n;
}

const char *listedName(int i)
{
  int k = listedPage(i);
  return k < 0 ? "" : T(PAGES[k].en);
}

bool listedCanHide(int i)
{
  int k = listedPage(i);
  return k >= 0 && PAGES[k].can_hide;
}

bool listedShown(int i)
{
  int k = listedPage(i);
  return k >= 0 && !(PAGES[k].can_hide && settings::pageHidden(PAGES[k].key));
}

void setListedShown(int i, bool shown)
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
  settings::applyOrWarn("hide=" + list + "\n");
  host().changed();
}

bool buttonPressed()
{
  if (cp::eggSilence()) {
    host().changed();
    return true;
  }
  if (!cp::alarm().ringing()) return false;
  cp::stopAlarm();
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// System pages
// ---------------------------------------------------------------------------------------------------------------------

StatusView statusView()
{
  StatusView v;
  int pct = -1;
  float volts = 0;
  host().battery(pct, volts, v.charging);
  v.batt_pct = std::clamp(pct, 0, 100);
  if (host().net_up()) {
    int rssi = host().rssi();
    v.wifi_bars = rssi > -60 ? 3 : rssi > -70 ? 2 : 1;
  }
  return v;
}

void infoView(const Time &now, InfoView &v)
{
  char text[80];
  int n = 0;
  auto row = [&](const char *label, const char *value) {
    v.label[n] = label;
    v.value[n] = value;
    n++;
  };
  SystemFacts f = {};
  host().system(f);
  int pct = -1;
  float volts = 0;
  bool charging = false;
  host().battery(pct, volts, charging);
  v.title = T("SYSTEM");
  v.status = statusView();
  snprintf(text, sizeof(text), "%s.local", host().device_name().c_str());
  row(T("Name"), text);
  if (host().net_up()) {
    snprintf(text, sizeof(text), "%s  (%d dBm)", host().ip().c_str(), host().rssi());
  } else {
    snprintf(text, sizeof(text), "%s", T("not connected"));
  }
  row("Wi-Fi", text);
  row(T("Firmware"), f.firmware);
  snprintf(text, sizeof(text), "ESP32-S3 rev %d, %u MHz", f.chip_rev, f.cpu_mhz);
  row(T("Chip"), text);
  snprintf(text, sizeof(text), "%04d-%02d-%02d %02d:%02d:%02d", now.year, now.month, now.day, now.hour, now.minute, now.second);
  row(T("Time"), text);
  v.left_rows = n;
  snprintf(text, sizeof(text), T("%u / %u KB free"), f.psram_free_kb, f.psram_total_kb);
  row("PSRAM", text);
  snprintf(text, sizeof(text), T("%u KB free"), f.heap_free_kb);
  row("Heap", text);
  snprintf(text, sizeof(text), "%.2f V (%d%%)", volts, pct);
  row(T("Battery"), text);
  snprintf(text, sizeof(text), T("%lu min"), (unsigned long)(host().now_ms() / 60000));
  row(T("Uptime"), text);
  v.rows = n;
  v.hint = T("Tap: next page · PWR: screen on/off · BOOT: brightness, hold 5 s: reset Wi-Fi");
}

void messageView(MessageView &v)
{
  v.title = nav().message_title;
  v.status = statusView();
  v.text = nav().message;
  v.hint = T("Tap: back to the clock");
}

void setupView(const char *ap_name, SetupView &v)
{
  v.title = T("Wi-Fi setup");
  v.steps[0] = T("1. Join this network with your phone, or scan the QR code:");
  v.steps[1] = T("2. On the page that opens: Configure WiFi, pick your network, enter its password");
  v.steps[2] = T("3. Device name, e.g. desk (then open desk.local/settings)");
  v.steps[3] = T("4. Save");
  v.network = ap_name;
  v.footer = T("If no page opens, go to 192.168.4.1 in a browser");
  v.qr = std::string("WIFI:T:nopass;S:") + ap_name + ";;";
}

void plainClock(const Time &now, std::string &time, std::string &date)
{
  char t[8], d[48];
  snprintf(t, sizeof(t), "%02d:%02d", now.hour, now.minute);
  snprintf(d, sizeof(d), "%s %d %s %d", Lang().weekday_long[now.weekday], now.day, Lang().month_long[now.month - 1], now.year);
  time = t;
  date = d;
}

}  // namespace pages
}  // namespace model

#endif
