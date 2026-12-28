#ifdef BOARD_TOUCH349

#include "Gadget.h"
#include <math.h>
#include <string.h>
#include "sdkconfig.h"
#include <stdlib.h>
#include <stdio.h>
#include "../../../core/Str.h"
#include "../../../app/alarm.h"
#include "../../../app/egg_timer.h"
#include "../../../app/display_policy.h"
#include "../../../model/ui_model.h"
#include <esp_log.h>
#include <algorithm>
#include <esp_timer.h>
#include "WeatherFaces.h"
#include "../../../ui/scenes/rocket.h"
#include "Apps.h"
#include "../../../ui/scenes/retro_scene.h"
#include "../../../core/Prefs.h"
#include "../../../core/Assets.h"
#include "../../../core/net.h"
#include "../../../core/state.h"
#include "../../../core/UpdateCheck.h"
#include "../../../ui/scenes/fireplace.h"
#include "../../../ui/scenes/fishtank.h"
#include "../../../ui/scenes/hourglass.h"
#include "../../../ui/scenes/lava.h"
#include "../../../app/motion/Motion.h"
#include "../../../ui/scenes/px.h"
#include "../../../ui/scenes/snowglobe.h"
#include "../../../app/radio/Radio.h"
#include "RadioFace.h"
#include "../../../app/settings/Settings.h"
#include "SettingsUi.h"
#include "../../../ui/scenes/seaside.h"
#include "../../../ui/scenes/study.h"
#include "Theme.h"
#include "../../../ui/scenes/look.h"
#include "../../../ui/scenes/surface.h"
#include "../../../ui/scenes/wave.h"
#include "../../../app/weather/Weather.h"
#include "../../../core/Weekday.h"


// ---------------------------------------------------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------------------------------------------------

static Prefs prefs;

// The swipe ring, its visibility, the auto page, hints, the banner and the gesture rules: model/ui_model.h.
using model::PAGES;
using model::PAGE_COUNT;
static_assert((int)model::Page::Clock == (int)Mode::Clock && (int)model::Page::Radio == (int)Mode::Radio &&
                  (int)model::Page::Settings == (int)Mode::Settings && (int)model::Page::App == (int)Mode::App,
              "model::Page mirrors Mode");
static_assert((int)model::Gesture::Tap == (int)Gesture::Tap && (int)model::Gesture::SwipeDown == (int)Gesture::SwipeDown,
              "model::Gesture mirrors Gesture");
static model::Page pageOf(Mode m) { return (model::Page)m; }
static Mode modeOf(model::Page p) { return (Mode)p; }

static model::RingFilter ringFilter()
{
  model::RingFilter f;
  for (int i = 0; i < PAGE_COUNT; i++) {
    if (PAGES[i].can_hide && settings::pageHidden(PAGES[i].key)) f.hidden |= 1u << i;
  }
  f.tools_listed = Apps_Count(Mode::Tools) > 0;
  f.play_listed = Apps_Count(Mode::Play) > 0;
  return f;
}
static bool pageInRing(int i) { return model::inRing(i, ringFilter()); }

static const char *weekdayName(int d, bool long_name = false)
{
  d = std::clamp(d, 0, 6);
  return long_name ? Lang().weekday_long[d] : Lang().weekday_short[d];
}
static const char *monthName(int m) { return Lang().month_upper[std::clamp(m, 1, 12) - 1]; }
// For the long date of the machine themes, whose fonts have lower case ("Saturday 21 Nov").

// Alarm: the rules in app/alarm.h; here the radio, the beeps and the screen
static app::Alarm clock_alarm;
static bool radio_by_alarm = false;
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

// First-visit hints: bits (bit = Mode value) kept in NVS ("hints2"); POST /cmd name=hints arg=reset brings them back.
static model::Hints hints;

// Countdown timer: minutes set with the buttons, counts down, rings (the interval programs come back later). The rules
// in app/egg_timer.h; here the beeps, the screen and NVS "egg".
using Phase = app::EggTimer::Phase;
static app::EggTimer egg;

// Radio page spectrum (display side: smoothed, with falling peaks)


static void savePrefs()
{
  prefs.putBool("al_on", clock_alarm.on);
  prefs.putUChar("al_h", clock_alarm.hour);
  prefs.putUChar("al_m", clock_alarm.minute);
  prefs.putUChar("st2", Radio_Station());
  prefs.putUChar("volume", Radio_Volume());
}

static std::string two(int v)
{
  char b[4];
  snprintf(b, sizeof(b), "%02d", v);
  return b;
}

// "14:05", or "02:05" with the 12-hour clock chosen in settings
static std::string hhmm(const DateTime &now)
{
  int h = now.hour;
  if (!settings::h24()) h = h % 12 == 0 ? 12 : h % 12;
  return two(h) + ":" + two(now.minute);
}

static std::string mss(int32_t secs)
{
  if (secs < 0) secs = 0;
  char b[12];
  snprintf(b, sizeof(b), "%d:%02d", (int)(secs / 60), (int)(secs % 60));
  return b;
}

static bool blinkOn(uint32_t period = 500) { return ((esp_timer_get_time() / 1000) / period) % 2 == 0; }

// ---------------------------------------------------------------------------------------------------------------------
// Alarm and timer logic
// ---------------------------------------------------------------------------------------------------------------------

static void stopAlarm()
{
  clock_alarm.stop();
  if (radio_by_alarm) {
    Radio_Stop();
    Radio_SetVolume(prefs.getUChar("volume", 30));
  }
  radio_by_alarm = false;
  state.dirty = true;
}

// The alarm rings (fired, or by hand): screen on, the clock, the radio unless it already plays.
static void alarmStarted()
{
  board().setDisplayOn(true);
  state.mode = Mode::Clock;
  state.mode_until_ms = 0;
  state.dirty = true;
  if (!Radio_Active()) {
    radio_by_alarm = true;
    Radio_Play(Radio_Station());
    Radio_RampVolume(60000);
  }
}

static void startAlarm()
{
  clock_alarm.ring(nowMs());
  alarmStarted();
}

static void alarmTick(const DateTime &now)
{
  int day = now.year * 400 + now.month * 32 + now.day;
  bool stream = radio_by_alarm && Radio_State() == RadioState::Playing;
  uint8_t ev = clock_alarm.tick(now.hour, now.minute, day, nowMs(), stream);
  if (ev & app::Alarm::Start) alarmStarted();
  if (ev & app::Alarm::Stop) stopAlarm();
  if (ev & app::Alarm::Beep) Radio_Beep(1046, 140, 3, 90);  // no stream: plain beeps
}

static int32_t eggLeftMs() { return egg.leftMs(nowMs()); }

static void timerTick()
{
  uint8_t ev = egg.tick(nowMs());
  if (ev & app::EggTimer::Finished) {
    board().setDisplayOn(true);
    state.mode = Mode::Timer;
    state.mode_until_ms = 0;
    state.dirty = true;
  }
  if (ev & app::EggTimer::Silenced) state.dirty = true;
  if (ev & app::EggTimer::Beep) Radio_Beep(1318, 110, 2, 90);
}

static void timerStartPause()
{
  if (egg.phase() == Phase::Idle && egg.setS() <= 0) return;
  if (egg.startPause(nowMs())) Radio_Beep(880, 60);
  state.dirty = true;
}

static void timerReset()
{
  egg.reset();
  state.dirty = true;
}

static void eggSet(int32_t secs)
{
  egg.set(secs);
  prefs.putUShort("egg", egg.setS());
  state.dirty = true;
}

// Minutes on or off: the running clock, the paused one, a ringing one (counts again) or the setting.
static void eggAddMinutes(int m)
{
  if (egg.addMinutes(m, nowMs())) prefs.putUShort("egg", egg.setS());
  state.dirty = true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------------------------------------------------

void Gadget_ClockView(const DateTime &now, model::ClockView &v)
{
  int wd = weekday(now.year, now.month, now.day);
  v.time = hhmm(now);
  v.second = now.second;
  v.h24 = settings::h24();
  v.period = v.h24 ? "24H" : now.hour < 12 ? "AM" : "PM";
  v.weekday = weekdayName(wd);
  v.weekday_long = weekdayName(wd, true);
  v.date = std::to_string(now.day) + " " + monthName(now.month);
  v.date_line = v.weekday + " " + v.date;
  v.ringing = clock_alarm.ringing();
  v.alarm_on = clock_alarm.on;
  v.alarm_lit = clock_alarm.on && (!v.ringing || blinkOn(300));
  v.alarm_time = two(clock_alarm.hour) + ":" + two(clock_alarm.minute);
  v.alarm_label = v.ringing ? T("WAKE UP!") : "ALARM";
  v.cursor = now.second % 2 == 0;
  v.battery = state.batt_pct >= 0 && state.batt_v > 0 ? state.batt_pct : -1;
  v.charging = state.charging;
  v.update = UpdateCheck_Newer();
  v.new_label = T("NEW");
  v.update_line = std::string(T("NEW ")) + v.update;
  v.batt_label = T("BATT ");
}

const uint16_t *Gadget_ClockArt()
{
  if (theme::current() == theme::VFD || theme::current() == theme::C64) return nullptr;
  return RetroWorld_Draw() ? surface::pixels() : nullptr;
}

void Gadget_Overlays(int &volume, std::string &banner_line)
{
  // the radio page shows the volume under the station's name
  volume = state.mode != Mode::Radio && volume_shown_ms && (esp_timer_get_time() / 1000) - volume_shown_ms < VOLUME_SHOW_MS
               ? Radio_Volume()
               : -1;
  bool full = state.mode == Mode::App && Apps_FullScreen();  // the lamp is one color all over
  banner_line = bannerOn() && !clock_alarm.ringing() && !full ? T(banner.text()) : "";
  if (state.mode == Mode::Settings && SettingsUi_Alert()) banner_line = SettingsUi_Alert();  // the Wi-Fi hold's question
}

void Gadget_RadioView(const DateTime &now, model::RadioView &v)
{
  static_assert(model::RadioView::BANDS == RADIO_BANDS && model::RadioView::TRACE == RADIO_TRACE, "radio view sizes");
  static_assert(model::RadioView::GROUPS >= settings::MAX_GROUPS, "radio view presets");
  int st = std::clamp(Radio_Station(), 0, settings::stationCount() - 1);
  const RadioStation &s = settings::station(st);
  RadioState rs = Radio_State();
  v.channel = "CH " + two(st + 1);
  v.genre = settings::group(s.group).name;
  str::upper(v.genre);
  v.station = s.name;
  v.time = hhmm(now);
  v.playing = rs == RadioState::Playing;
  v.failed = rs == RadioState::Failed;
  v.station_index = st;
  v.station_count = settings::stationCount();
  v.group = s.group;
  v.groups = std::min(settings::groupCount(), model::RadioView::GROUPS);
  for (int i = 0; i < v.groups; i++) {
    v.genres[i] = settings::group(i).key;
    str::upper(v.genres[i]);
  }
  v.volume = volume_shown_ms && (esp_timer_get_time() / 1000) - volume_shown_ms < VOLUME_SHOW_MS ? Radio_Volume() : -1;
  v.volume_label = T("VOL");
  // under the name: what is playing; the machines' 16 px cells take the shorter wording (20 fit beside the companion)
  std::string dots = str::sub(std::string("..."), 0, (int)((esp_timer_get_time() / 1000) / 400 % 4));
  switch (rs) {
    case RadioState::Off:
      v.line = T("STOPPED · TAP TO PLAY");
      v.line_narrow = T("STOPPED: TAP TO PLAY");
      break;
    case RadioState::Connecting: v.line = v.line_narrow = std::string(T("CONNECTING")) + dots; break;
    case RadioState::Failed:
      v.line = T("NO SIGNAL · TAP TO RETRY");
      v.line_narrow = T("NO SIGNAL: TAP AGAIN");
      break;
    case RadioState::Playing:
      v.line = Radio_Title();
      if (!v.line.length()) v.line = T("LIVE");
      v.line_narrow = v.line;
      break;
  }
  v.companion = RadioFace_Slot();
  v.eq = (model::RadioView::Eq)RadioFace_Spectrum(v.level, v.peak, v.needle, v.trace);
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
  art.companion = RadioFace_Companion(cells, art.unlit, art.glow_key, art.glow) ? cells : nullptr;
}

// The sky over the desk, one 100x34 dot matrix (4 px pitch) right of the readings: the weather itself fills it, a
// striped synthwave sun, a crescent with stars, drifting clouds in two layers, rain, snow, fog bands, lightning.

static constexpr int SKY_X = 232, SKY_C = 100, SKY_R = 34;
static uint16_t sky[SKY_R][SKY_C];

static uint32_t hash32(uint32_t v)
{
  v ^= v >> 16;
  v *= 0x7feb352d;
  v ^= v >> 15;
  v *= 0x846ca68b;
  return v ^ (v >> 16);
}

static void put(int c, int r, uint16_t col)
{
  if (c >= 0 && c < SKY_C && r >= 0 && r < SKY_R) sky[r][c] = col;
}

static float wrap(float v, float span)
{
  v = fmodf(v, span);
  return v < 0 ? v + span : v;
}

// Puffy cloud shape inside a w x h box: four overlapping puffs on a flat base.
static bool inCloud(float lx, float ly, float w, float h)
{
  if (ly < 0 || ly > h - 1 || lx < 0 || lx > w) return false;
  auto in = [&](float cx, float cy, float r) { return (lx - cx) * (lx - cx) + (ly - cy) * (ly - cy) <= r * r; };
  return in(0.20f * w, 0.70f * h, 0.30f * h) || in(0.42f * w, 0.45f * h, 0.45f * h) ||
         in(0.66f * w, 0.52f * h, 0.40f * h) || in(0.84f * w, 0.72f * h, 0.28f * h) ||
         (lx >= 0.20f * w && lx <= 0.84f * w && ly >= 0.70f * h);
}

// Filled cloud with a lit rim; it hides whatever was stamped behind it.
static void stampCloud(float x, int y, int w, int h, uint16_t fill, uint16_t edge)
{
  for (int r = std::max(0, y); r < std::min(SKY_R, y + h); r++) {
    for (int c = std::max(0, (int)floorf(x)); c < std::min(SKY_C, (int)ceilf(x + w) + 1); c++) {
      float lx = c - x, ly = r - y;
      if (!inCloud(lx, ly, w, h)) continue;
      bool rim = !inCloud(lx - 1, ly, w, h) || !inCloud(lx + 1, ly, w, h) || !inCloud(lx, ly - 1, w, h) ||
                 !inCloud(lx, ly + 1, w, h);
      sky[r][c] = rim ? edge : fill;
    }
  }
}

// A row of clouds wrapping around the sky: n clouds of w x h at row y, drifting right at speed cells per second.
static void cloudRow(uint32_t t, int n, int w, int h, int y, float speed, int seed, uint16_t fill, uint16_t edge)
{
  float span = SKY_C + w + 6;
  for (int i = 0; i < n; i++) {
    float x = wrap(i * span / n + seed + t * speed / 1000.0f, span) - w - 3;
    int dy = (int)(hash32(seed * 7 + i) % 5) - 2;
    stampCloud(x, y + dy, w, h, fill, edge);
  }
}

// A low, closed cloud deck for rain and snow: two layers, the front one lit.
static void overcast(uint32_t t, bool flash)
{
  cloudRow(t, 4, 40, 16, -6, 0.5f, 11, scenes::look().pal.ghost, scenes::look().pal.dim);
  cloudRow(t, 3, 48, 18, -2, 0.9f, 40, flash ? scenes::look().pal.dim : scenes::look().pal.halo, flash ? scenes::look().pal.hot : scenes::look().pal.lit);
}

static void sun(int cx, int cy, int rad, uint32_t t)
{
  for (int k = 0; k < 12; k++) {  // rays, turning slowly
    float a = k * M_PI / 6 + t * 0.00012f;
    int len = k % 2 ? 2 : 4;
    for (int d = rad + 3; d < rad + 3 + len; d++) put(cx + lroundf(cosf(a) * d), cy + lroundf(sinf(a) * d), scenes::look().pal.dim);
  }
  for (int r = -rad; r <= rad; r++) {
    // synthwave stripes, wider towards the bottom
    if (r > rad / 4 && ((r - rad / 4) % 3 == 1 || (r > rad / 2 && (r - rad / 4) % 3 == 2))) continue;
    for (int c = -rad; c <= rad; c++) {
      if (c * c + r * r <= rad * rad + rad) put(cx + c, cy + r, scenes::look().pal.hot);
    }
  }
}

static void stars(uint32_t t, int n)
{
  for (int i = 0; i < n; i++) {
    uint32_t h = hash32(i + 1);
    int c = h % SKY_C, r = (h >> 8) % SKY_R;
    uint32_t tw = (t / 400 + (h >> 16)) % 9;
    if (tw < 7) put(c, r, tw == 0 ? scenes::look().pal.lit : (i % 3 ? scenes::look().pal.ghost : scenes::look().pal.dim));
  }
  uint32_t ph = t % 11000;  // a shooting star every 11 s
  if (ph < 700) {
    uint32_t h = hash32(t / 11000);
    float p = ph / 700.0f;
    int c0 = 10 + h % 50, r0 = 2 + (h >> 8) % 6;
    for (int k = 0; k < 6; k++) {
      float q = p - k * 0.04f;
      if (q < 0) break;
      put(c0 + lroundf(q * 40), r0 + lroundf(q * 14), k == 0 ? scenes::look().pal.hot : scenes::look().pal.dim);
    }
  }
}

static void moon(int cx, int cy, int rad)
{
  for (int r = -rad; r <= rad; r++) {
    for (int c = -rad; c <= rad; c++) {
      if (c * c + r * r > rad * rad + rad) continue;
      int bc = c - rad / 2 - 1, br = r + rad / 3;  // the bite that makes it a crescent
      put(cx + c, cy + r, bc * bc + br * br <= rad * rad ? scenes::look().pal.ghost : scenes::look().pal.lit);
    }
  }
}

static void rain(uint32_t t, int n, float rows_per_s, float slant, bool streak)
{
  for (int i = 0; i < n; i++) {
    uint32_t h = hash32(i * 13 + 5);
    float y = 8 + wrap((h >> 8) % 26 + t * rows_per_s / 1000.0f, 27);
    float x = (h % (SKY_C + 12)) - (y - 8) * slant;
    int c = lroundf(x), r = (int)y;
    put(c, r, scenes::look().pal.lit);
    if (streak) put(lroundf(x + slant), r - 1, scenes::look().pal.dim);
  }
}

static void snow(uint32_t t)
{
  for (int i = 0; i < 42; i++) {
    uint32_t h = hash32(i * 29 + 3);
    float y = 9 + wrap((h >> 8) % 25 + t * 3.2f / 1000.0f * (1 + (h >> 20) % 3 * 0.3f), 26);
    int c = lroundf((h % SKY_C) + sinf(t * 0.0012f + i) * 1.6f), r = (int)y;
    if (i % 3 == 0) {  // a big flake
      put(c, r, scenes::look().pal.lit);
      put(c - 1, r, scenes::look().pal.dim);
      put(c + 1, r, scenes::look().pal.dim);
      put(c, r - 1, scenes::look().pal.dim);
      put(c, r + 1, scenes::look().pal.dim);
    } else {
      put(c, r, i % 2 ? scenes::look().pal.lit : scenes::look().pal.dim);
    }
  }
}

// A forked bolt every 4.6 s; true during its first flash.
static bool bolt(uint32_t t)
{
  uint32_t ph = t % 4600;
  if (ph > 300) return false;
  uint32_t seed = t / 4600;
  int c = 14 + hash32(seed) % 76;
  for (int r = 12; r < SKY_R; r++) {
    c += (int)(hash32(seed * 31 + r) % 3) - 1;
    put(c, r, scenes::look().pal.hot);
    if (r == 20) {  // a short fork
      for (int k = 1; k < 6; k++) put(c + k, r + k, scenes::look().pal.hot);
    }
  }
  return ph < 90;
}

static void fog(uint32_t t)
{
  for (int k = 0; k < 8; k++) {
    int r = 2 + k * 4 + (k % 2);
    float off = t * (0.8f + k * 0.25f) / 1000.0f * (k % 2 ? 1 : -1);
    int len = 9 + (k * 5) % 8;
    for (int c = 0; c < SKY_C; c++) {
      if (wrap(c + off + k * 7, 24) < len) put(c, r, k % 2 ? scenes::look().pal.dim : scenes::look().pal.halo);
    }
  }
}

// The VFD weather sky: fills the matrix cells (drawn by ui/fx/dot_matrix on the native weather page).
static void skyCells(Sky s, bool day)
{
  uint32_t t = (uint32_t)(esp_timer_get_time() / 1000);  // animation phase; wraps like a 32-bit ms counter
  memset(sky, 0, sizeof(sky));
  switch (s) {
    case Sky::Clear:
      if (day) {
        sun(50, 17, 10, t);
      } else {
        stars(t, 60);
        moon(66, 13, 9);
      }
      break;
    case Sky::PartCloud:
      if (day) {
        sun(34, 15, 9, t);
      } else {
        stars(t, 40);
        moon(34, 12, 8);
      }
      cloudRow(t, 2, 40, 16, 13, 1.1f, 30, scenes::look().pal.halo, scenes::look().pal.lit);
      break;
    case Sky::Cloud:
      cloudRow(t, 4, 40, 16, 0, 0.5f, 11, scenes::look().pal.ghost, scenes::look().pal.dim);
      cloudRow(t, 3, 48, 18, 9, 0.9f, 40, scenes::look().pal.halo, scenes::look().pal.lit);
      cloudRow(t, 2, 44, 17, 18, 1.4f, 77, scenes::look().pal.halo, scenes::look().pal.lit);
      break;
    case Sky::Fog: fog(t); break;
    case Sky::Drizzle:
      rain(t, 28, 9, 0.15f, false);
      overcast(t, false);
      break;
    case Sky::Rain:
      rain(t, 55, 16, 0.3f, true);
      overcast(t, false);
      break;
    case Sky::Shower:
      rain(t, 90, 22, 0.5f, true);
      overcast(t, false);
      break;
    case Sky::Snow:
      snow(t);
      overcast(t, false);
      break;
    case Sky::Storm: {
      rain(t, 80, 22, 0.5f, true);
      bool flash = bolt(t);
      overcast(t, flash);
      break;
    }
    default: stars(t, 20); break;
  }
}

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
  Sky s = shownSky(w);
  v.valid = w.valid;
  char t[8];
  if (w.valid) snprintf(t, sizeof(t), "%2d", w.temp);
  else strcpy(t, "--");
  v.temp = t;
  v.sky = (model::Sky)s;
  v.day = shownDay(w);
  v.condition = s != Sky::Unknown ? Weather_SkyName(s) : T("WAIT");
  std::string hum = Percent(w.humidity);
  v.hum_line = std::string(T("HUM ")) + hum;
  v.wind_line = std::string(T("WIND ")) + std::to_string(w.wind);
  v.compact_line = hum + "  " + std::to_string(w.wind) + (settings::fahrenheit() ? " MPH" : T(" KM/H"));
  for (int i = 0; i < 3; i++) {
    const WeatherDay &d = w.next[i];
    v.days[i].shown = d.weekday >= 0;
    if (!v.days[i].shown) continue;
    v.days[i].sky = (model::Sky)d.sky;
    v.days[i].name = weekdayName(d.weekday);
    v.days[i].t_max = std::to_string(d.t_max);
    v.days[i].t_min = std::to_string(d.t_min);
    v.days[i].rain = d.rain >= 0 ? std::string(T("RAIN ")) + Percent(d.rain) : std::string();
    v.days[i].rain_hot = d.rain >= 50;
  }
}

void Gadget_WeatherArt(bool fresh, ui::screens::WeatherArt &art)
{
  WeatherNow w = Weather_Get();
  Sky s = shownSky(w);
  bool day = shownDay(w);
  if (theme::current() == theme::VFD) {
    skyCells(s, day);
    art.sky = &sky[0][0];
    art.sky_unlit = scenes::look().pal.faint;
    art.glow_key[0] = scenes::look().pal.lit;
    art.glow_key[1] = scenes::look().pal.hot;
    art.glow[0] = scenes::look().pal.halo;
    art.glow[1] = scenes::look().pal.hoth;
    return;
  }
  art.picture = WeatherFaces_Art(s, day, fresh, art.picture_changed);
}

static const int8_t COUNT_STEPS[] = { -1, 1, 5, 10 };
static const char *const COUNT_LABELS[] = { N_("-1 MIN"), N_("+1 MIN"), N_("+5 MIN"), N_("+10 MIN"), "RESET" };
static const char *countLabel(int i) { return i == 4 ? TCTX("count", "RESET") : T(COUNT_LABELS[i]); }

void Gadget_TimerView(model::TimerView &v)
{
  using S = model::TimerView::State;
  Phase ph = egg.phase();
  bool done = ph == Phase::Done;
  v.state = ph == Phase::Running ? S::Running : ph == Phase::Paused ? S::Paused : done ? S::Done : S::Idle;
  int32_t left_s = (eggLeftMs() + 999) / 1000;
  v.digits = mss(left_s);
  if (v.digits.length() < 5) v.digits = " " + v.digits;
  v.digits_lit = ph != Phase::Paused || blinkOn(400);
  if (done && !blinkOn(300)) v.digits_lit = false;
  v.state_lit = !done || blinkOn(300);
  v.title = T("TIMER");
  v.setting = std::string(T("SET ")) + mss(egg.setS());
  v.armed = egg.setS() > 0;
  v.state_line = ph == Phase::Running ? T("RUNNING") : ph == Phase::Paused ? T("PAUSED") :
                 done ? T("TIME'S UP!") : v.armed ? T("TAP: START") : T("PICK A TIME");
  int32_t total = std::max<int32_t>(1, egg.setS() * 1000);
  v.progress = ph == Phase::Idle ? 0 : done ? 1000 : std::clamp((int)(1000 * (1 - (float)eggLeftMs() / total)), 0, 1000);
  for (int i = 0; i < 5; i++) v.buttons[i] = countLabel(i);
}

// The timer's legacy layer: the theme's picture (machines) and the rocket, redrawn only when it can have changed
// (fresh: the canvas may hold another page; a theme switch; the launch running).
const uint16_t *Gadget_TimerArt(bool fresh, bool &changed)
{
  static int last_theme = -1;
  static bool last_done = false;
  bool done = egg.phase() == Phase::Done;
  uint32_t launch = done ? (uint32_t)((esp_timer_get_time() / 1000) - egg.doneMs()) : 0;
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
  prefs.begin("gadget", false);
  px::begin();
  int old_theme = prefs.isKey("theme") ? prefs.getUChar("theme", 2) : -1;  // pre-1.1 scene colors, migrated once
  theme::begin(old_theme);
  if (old_theme >= 0) prefs.remove("theme");
  clock_alarm.on = prefs.getBool("al_on", false);
  clock_alarm.hour = prefs.getUChar("al_h", 7);
  clock_alarm.minute = prefs.getUChar("al_m", 30);
  egg.set(prefs.getUShort("egg", 600));
  Radio_Begin(bus, amp);
  Radio_SetVolume(prefs.getUChar("volume", 30));
  // the radio starts silent: only select the saved station. Radio_Play here would send the radio task a connect,
  // which could reach lwIP before Net_Begin has created the TCP/IP stack (an assert)
  Radio_Select(prefs.getUChar("st2", 6));
  hints.seen = prefs.getUInt("hints2", 0);
  if (prefs.isKey("hints")) {  // before the Tools page the bits counted ring positions: carry them over by page
    hints.seen |= model::Hints::migrate(prefs.getUShort("hints", 0));
    prefs.putUInt("hints2", hints.seen);
    prefs.remove("hints");
  }
  Weather_Begin();
  UpdateCheck_Begin([]() { return Radio_Active(); });  // check only; waits while the radio plays
  Motion_Begin(bus);
}

static model::AutoPage auto_page;

static void autoPage()
{
  model::Page next;
  if (auto_page.tick(nowMs(), pageOf(state.mode), SettingsUi_CycleMin(), clock_alarm.ringing(), ringFilter(), next)) {
    state.mode = modeOf(next);
    state.dirty = true;
  }
}

static void hintTick()
{
  static Mode last = Mode::Info;  // not a ring page: the first tick counts as entering the current one
  if (state.mode != last) {
    last = state.mode;
    banner.clear();
    if (const char *h = hints.enter(pageOf(state.mode))) {
      prefs.putUInt("hints2", hints.seen);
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
  in.ringing = clock_alarm.ringing();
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

void Gadget_Tick(const DateTime &now)
{
  settings::tick();
  hintTick();
  dimTick(now);
  SettingsUi_Tick();
  autoPage();
  alarmTick(now);
  for (int i = 0; i < PAGE_COUNT; i++) {  // the page on screen was just hidden (web settings): back to the clock
    if (PAGES[i].page == pageOf(state.mode) && !pageInRing(i) && !clock_alarm.ringing()) {
      state.mode = Mode::Clock;
      state.dirty = true;
    }
  }
  timerTick();
  Apps_Tick();
  Study_Tick();
  Motion_Update();
}

bool Gadget_Draws(Mode m)
{
  return m == Mode::Clock || m == Mode::Radio || m == Mode::Weather || m == Mode::Aquarium || m == Mode::Snow || m == Mode::Timer ||
         m == Mode::Fire || m == Mode::Sea || m == Mode::Study || m == Mode::Wave || m == Mode::Lava ||
         m == Mode::Hourglass || m == Mode::Settings || m == Mode::Tools || m == Mode::Play || m == Mode::App;
}

bool Gadget_IsScene(Mode m)
{
  return m == Mode::Aquarium || m == Mode::Snow || m == Mode::Fire || m == Mode::Sea || m == Mode::Study ||
         m == Mode::Wave || m == Mode::Lava || m == Mode::Hourglass;
}

// One frame of the current scene, simulation and drawing as before, into the canvas (whatever buffer surface::pixels() is).
static DateTime scene_now;
static bool scene_pending = false, canvas_has_scene = false;
static uint32_t scene_raster_us = 0;

static void sceneDraw()
{
  px::cornerReset();
  std::string corner = hhmm(scene_now);
  switch (state.mode) {
    case Mode::Aquarium: {
      WeatherNow w = Weather_Get();
      if (w.valid) corner += "  " + std::to_string(w.temp) + "°";
      Fishtank_Draw(corner.c_str());
      break;
    }
    case Mode::Snow: Snowglobe_Draw(corner.c_str()); break;
    case Mode::Fire: Fireplace_Draw(corner.c_str()); break;
    case Mode::Sea: Seaside_Draw(corner.c_str()); break;
    case Mode::Study: Study_Draw(corner.c_str()); break;
    case Mode::Wave: Wave_Draw(corner.c_str()); break;
    case Mode::Lava: Lava_Draw(""); break;
    case Mode::Hourglass: Hourglass_Draw(""); break;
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
  v.frame = state.mode != Mode::Hourglass;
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

static uint32_t frameMsBase(Mode m);
int Gadget_Gallery() { return gallery_mode; }

uint32_t Gadget_FrameMs(Mode m)
{
  uint32_t ms = frameMsBase(m);
  if (banner.pending() && (!ms || ms > 100)) ms = 100;  // so the banner leaves on time
  return ms;
}

static uint32_t frameMsBase(Mode m)
{
  if (volume_shown_ms && (esp_timer_get_time() / 1000) - volume_shown_ms < VOLUME_SHOW_MS + 100) return 100;
  switch (m) {
    case Mode::Clock: return theme::current() == theme::C64 ? 50 : clock_alarm.ringing() ? 150 : 500;
    case Mode::Radio: return 50;
    case Mode::Weather: return 60;
    case Mode::Aquarium: return 50;
    case Mode::Snow:
    case Mode::Fire:
    case Mode::Sea:
    case Mode::Study:
    case Mode::Wave:
    case Mode::Lava:
    case Mode::Hourglass: return 50;
    case Mode::Timer: return egg.phase() == Phase::Running || egg.phase() == Phase::Done ? 60 : 400;
    case Mode::Settings: return SettingsUi_Busy() ? 150 : 1000;
    case Mode::App: return Apps_FrameMs();
    default: return 0;
  }
}

static void goPage(int dir)
{
  state.mode = modeOf(model::step(pageOf(state.mode), dir, ringFilter()));
  state.mode_until_ms = 0;
  state.dirty = true;
}

static void changeVolume(int delta)
{
  Radio_SetVolume(Radio_Volume() + delta);
  prefs.putUChar("volume", Radio_Volume());
  volume_shown_ms = (esp_timer_get_time() / 1000);
  if (!Radio_Active()) Radio_Beep(880, 60);  // something to hear the new level by
  state.dirty = true;
}

static void tapClock(int x, int y)
{
  if (x < 480) return;
  if (y >= 88 && y < 116) {
    clock_alarm.on = !clock_alarm.on;
  } else if (y >= 116 && x < 553) {
    clock_alarm.hour = (clock_alarm.hour + 1) % 24;
    clock_alarm.on = true;
  } else if (y >= 116) {
    clock_alarm.minute = (clock_alarm.minute + 5) % 60;
    clock_alarm.on = true;
  } else {
    return;
  }
  savePrefs();
  Radio_Beep(clock_alarm.on ? 1046 : 523, 60);
}

static void tapRadio(int x, int y)
{
  if (y >= 130) {
    int n = settings::stationCount();
    int g = (x - 16) / 87;
    if (g >= settings::groupCount()) return;
    int cur = std::clamp(Radio_Station(), 0, n - 1);
    int pick = -1;
    if (settings::station(cur).group == g && Radio_On()) {  // same genre again: next station in it
      for (int i = 1; i <= n && pick < 0; i++) {
        int k = (cur + i) % n;
        if (settings::station(k).group == g) pick = k;
      }
    } else {
      for (int k = 0; k < n && pick < 0; k++) {
        if (settings::station(k).group == g) pick = k;
      }
    }
    if (pick >= 0) Radio_Play(pick);
  } else {
    Radio_Toggle();
  }
  prefs.putUChar("st2", Radio_Station());
}

static void tapTimer(int x, int y)
{
  if (y >= 130) {
    int i = std::clamp((x - 16) / 122, 0, 4);
    if (i == 4) {
      eggSet(0);
    } else {
      eggAddMinutes(COUNT_STEPS[i]);
    }
    Radio_Beep(1046, 30);
  } else {
    timerStartPause();
  }
}

bool Gadget_TouchDown(int x, int y)
{
  if (state.mode != Mode::App || clock_alarm.ringing() || egg.phase() == Phase::Done || (banner.prompt && bannerOn())) return false;
  if (!Apps_TouchDown(x, y)) return false;
  auto_page.touched(nowMs());
  state.dirty = true;
  return true;
}

void Gadget_Gesture(Gesture g, int x, int y)
{
  auto_page.touched(nowMs());
  model::RouteIn in;
  in.page = pageOf(state.mode);
  in.prompt_on = banner.prompt && bannerOn();
  in.ringing = clock_alarm.ringing();
  in.timer_done = egg.phase() == Phase::Done;
  in.app_open = state.mode == Mode::App;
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
    case model::Route::StopAlarm: stopAlarm(); return;
    case model::Route::SilenceTimer:  // any touch silences the egg timer
      egg.silence();
      state.dirty = true;
      return;
    case model::Route::ToApp: return;  // not reached: route() gives ToApp only before the app declined
    case model::Route::NextPage: goPage(1); return;
    case model::Route::PrevPage: goPage(-1); return;
    case model::Route::SettingsStep: SettingsUi_Step(arg); break;
    case model::Route::Volume: changeVolume(arg); return;
    case model::Route::PageHold:
      if (state.mode == Mode::Clock) {
        clock_alarm.on = !clock_alarm.on;
        savePrefs();
        Radio_Beep(clock_alarm.on ? 1046 : 523, 60);
      } else if (state.mode == Mode::Timer) {
        timerReset();
      } else if (state.mode == Mode::Study) {
        Study_Reset();
      } else if (state.mode == Mode::Hourglass) {
        Hourglass_Reset();
      } else if (state.mode == Mode::Snow) {
        Snowglobe_Hold();
      } else if (state.mode == Mode::Aquarium) {
        Fishtank_Hold();
      } else if (state.mode == Mode::Fire) {
        Fireplace_Hold();
      } else if (state.mode == Mode::Sea) {
        Seaside_Hold();
      } else if (state.mode == Mode::Wave) {
        Wave_Hold();
      } else if (state.mode == Mode::Radio) {
        RadioFace_Hold(x, y);
      } else if (state.mode == Mode::Settings) {
        SettingsUi_Hold();
      }
      break;
    case model::Route::PageTap:
      switch (state.mode) {
        case Mode::Clock: tapClock(x, y); break;
        case Mode::Radio: tapRadio(x, y); break;
        case Mode::Weather:  // the next days for 12 s; a second tap goes back
          forecast_until = forecast_until && (esp_timer_get_time() / 1000) - forecast_until < 0 ? 0 : (esp_timer_get_time() / 1000) + 12000;
          break;
        case Mode::Aquarium: Fishtank_Feed(x); break;
        case Mode::Snow: Snowglobe_Tap(x, y); break;
        case Mode::Fire: Fireplace_Tap(x, y); break;
        case Mode::Sea: Seaside_Tap(x, y); break;
        case Mode::Study: Study_Tap(); break;
        case Mode::Wave: Wave_Tap(x); break;
        case Mode::Lava: Lava_Tap(); break;
        case Mode::Hourglass: Hourglass_Tap(); break;
        case Mode::Timer: tapTimer(x, y); break;
        case Mode::Settings: SettingsUi_Tap(x, y); break;
        case Mode::Tools:
        case Mode::Play: Apps_TapMenu(state.mode, x, y); break;
        default:
          if (!Gadget_Draws(state.mode)) {  // message, info, image: back home
            state.mode = Mode::Clock;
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
      prefs.putUInt("hints2", 0);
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
    prefs.putUChar("st2", Radio_Station());
#if CONFIG_PHOSPHOR_UI_GALLERY
  } else if (name == "gallery") {
    gallery_mode = arg == "on" ? 1 : arg == "overlays" ? 2 : 0;
    state.mode = Mode::Clock;
    state.dirty = true;
#endif
  } else if (name == "vol") {
    if (arg.length()) {
      Radio_SetVolume(atol(arg.c_str()));
      prefs.putUChar("volume", Radio_Volume());
      volume_shown_ms = (esp_timer_get_time() / 1000);
    }
  } else if (name == "alarm") {
    if (arg == "on" || arg == "off") {
      clock_alarm.on = arg == "on";
    } else if (size_t colon = arg.find(':'); colon != std::string::npos && colon > 0) {
      clock_alarm.hour = std::clamp<long>(atol(arg.c_str()), 0, 23);
      clock_alarm.minute = std::clamp<long>(atol(arg.c_str() + colon + 1), 0, 59);
      clock_alarm.on = true;
    } else if (arg == "ring") {
      startAlarm();
    } else if (arg == "stop") {
      stopAlarm();
    }
    savePrefs();
  } else if (name == "timer") {
    if (arg == "start") {
      timerStartPause();
    } else if (arg == "reset") {
      timerReset();
    } else if (arg.starts_with("+") || arg.starts_with("-")) {
      eggAddMinutes(atol(arg.c_str()));  // minutes
    } else if (arg.length()) {
      eggSet(atol(arg.c_str()));  // seconds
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
    state.mode = Mode::Settings;
  } else if (name == "snow") {
    // snow page: "globe" toggles the snow globe; "auto" | "on" | "off" = holiday lights; "sleigh" | "star" = now
    if (arg == "globe") Snowglobe_Hold();
    else if (arg == "sleigh" || arg == "star" || arg == "deer") Snowglobe_Show(arg.c_str());
    else if (arg == "auto" || arg == "on" || arg == "off") SettingsUi_SetHolidays(arg == "auto" ? 0 : arg == "on" ? 1 : 2);
    state.mode = Mode::Snow;
  } else if (name == "radioface") {
    // radio page looks: "eq" | "comp" = next equalizer / companion, "eq<n>" | "comp<n>" = that one
    RadioFace_Command(arg);
    state.mode = Mode::Radio;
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
           theme::def().key, theme::naturalScenes() ? "true" : "false", RS[(int)Radio_State()], Radio_Station(), settings::station(Radio_Station()).name.c_str(), title.c_str(), Radio_Volume(), clock_alarm.hour,
           clock_alarm.minute, clock_alarm.on ? "true" : "false", clock_alarm.ringing() ? "true" : "false", mss((eggLeftMs() + 999) / 1000).c_str(), (int)egg.phase(), ax, ay, az, RadioFace_Status().c_str());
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
  in.ringing = clock_alarm.ringing();
  in.timer_busy = egg.phase() == Phase::Running || egg.phase() == Phase::Done;
  in.radio_active = Radio_Active();
  in.study = Study_Running();
  in.alarm_on = clock_alarm.on;
  in.alarm_min = clock_alarm.hour * 60 + clock_alarm.minute;
  return in;
}

bool Gadget_ButtonPressed()
{
  if (egg.silence()) {
    state.dirty = true;
    return true;
  }
  if (!clock_alarm.ringing()) return false;
  stopAlarm();
  return true;
}

#endif
