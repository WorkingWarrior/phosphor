#ifdef BOARD_TOUCH349

#include "Gadget.h"
#include <math.h>
#include <string.h>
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
#include "ClockFaces.h"
#include "TimerFaces.h"
#include "Apps.h"
#include "RetroScene.h"
#include "../../../core/Prefs.h"
#include "../../../core/Assets.h"
#include "../../../core/net.h"
#include "../../../core/state.h"
#include "../../../core/UpdateCheck.h"
#include "Fireplace.h"
#include "Fishtank.h"
#include "Forecast.h"
#include "Hourglass.h"
#include "Lava.h"
#include "Motion.h"
#include "Px.h"
#include "Snowglobe.h"
#include "Radio.h"
#include "RadioFace.h"
#include "Settings.h"
#include "SettingsUi.h"
#include "Seaside.h"
#include "Study.h"
#include "Theme.h"
#include "Vfd.h"
#include "Wave.h"
#include "Weather.h"
#include "../../../core/Weekday.h"

using namespace vfd;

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
static const char *monthTitle(int m) { return Lang().month_title[std::clamp(m, 1, 12) - 1]; }

// Alarm: the rules in app/alarm.h; here the radio, the beeps and the screen
static app::Alarm clock_alarm;
static bool radio_by_alarm = false;
static int64_t nowMs() { return esp_timer_get_time() / 1000; }

// Volume overlay
static int64_t volume_shown_ms = 0;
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

// Battery level under the seconds: outline, fill by percent, the number; a bolt while charging (state.charging, which
// the battery code infers from the voltage: the board has no charge pin).
static void drawBatteryBadge(const DateTime &now)
{
  if (state.batt_pct < 0 || state.batt_v <= 0) return;
  bool charging = state.charging;
  int pct = std::clamp(state.batt_pct, 0, 100);
  int x = 412, y = 122;
  uint16_t ink = pct <= 15 && !charging ? HOT : DIM;
  frame(x, y, 34, 18, ink);
  rect(x + 34, y + 5, 3, 8, ink);
  rect(x + 3, y + 3, 28 * pct / 100, 12, ink);
  if (charging) {
    static const char *const BOLT[] = { "..##", ".##.", "####", ".##.", "##.." };
    sprite(BOLT, 5, x + 42, y + 4, 2, HOT);
  }
  char buf[8];
  snprintf(buf, sizeof(buf), "%d%%", pct);
  text(buf, x, y + 26, 2, DIM_INK);
}

// Seconds as one magenta dot walking clockwise around the screen edge: 60 stops from the top middle, faint marks at
// the empty ones.
static void drawSecondDot(int second)
{
  const int x0 = 4, y0 = 4, x1 = W - 5, y1 = H - 5;
  const float w = x1 - x0, h = y1 - y0, per = 2 * (w + h);
  auto at = [&](int i, int &x, int &y) {
    float d = fmodf(w / 2 + i * per / 60, per);  // start at the top middle
    if (d < w) x = x0 + d, y = y0;
    else if ((d -= w) < h) x = x1, y = y0 + d;
    else if ((d -= h) < w) x = x1 - d, y = y1;
    else x = x0, y = y1 - (d - w);
  };
  for (int i = 0; i < 60; i++) {
    int x, y;
    at(i, x, y);
    rect(x - 1, y - 1, i % 5 ? 2 : 3, i % 5 ? 2 : 3, i % 15 ? GHOST : DIM);
  }
  int x, y;
  at(second, x, y);
  rect(x - 6, y - 6, 12, 12, HOTH);
  rect(x - 4, y - 4, 8, 8, HOT);
}

static void drawClock(const DateTime &now)
{
  if (theme::current() != theme::VFD) {
    if (theme::current() == theme::C64 || !RetroWorld_Draw()) clear();
    int wd = weekday(now.year, now.month, now.day);
    std::string date = std::to_string(now.day) + " " + monthName(now.month);
    ClockFace face = { hhmm(now), std::string(weekdayName(wd)) + " " + date,
                       std::string(weekdayName(wd, true)) + " " + std::to_string(now.day) + " " + monthTitle(now.month),
                       clock_alarm.ringing() ? std::string(T("WAKE UP!")) : two(clock_alarm.hour) + ":" + two(clock_alarm.minute),
                       clock_alarm.on && (!clock_alarm.ringing() || blinkOn(300)), clock_alarm.ringing(), now.second % 2 == 0, state.batt_pct, state.charging,
                       std::string(weekdayName(wd, true)), std::string(weekdayName(wd)), date,
                       settings::h24() ? "24H" : now.hour < 12 ? "AM" : "PM",
                       two(clock_alarm.hour) + ":" + two(clock_alarm.minute), clock_alarm.on, now.second,
                       UpdateCheck_Newer() };
    ClockFaces_Draw(face);
    return;
  }
  clear();
  std::string hm = hhmm(now);
  // VFD draws ghost 8s, so the digits fill their cells; the machines show only the lit ones, which leaves a gap on the left
  seg(hm.c_str(), theme::current() == theme::VFD ? 20 : 10, 24, 78, 124, 12, 12, { LIT, HALO, GHOST });
  drawSecondDot(now.second);
  bool alarm_lit = clock_alarm.on && (!clock_alarm.ringing() || blinkOn(300));
  text("AL", 412, 26, 2, clock_alarm.on ? HOT_INK : GHOST_INK);
  if (settings::h24()) text("24H", 412, 48, 2, GHOST_INK);
  else text(now.hour < 12 ? "AM" : "PM", 412, 48, 2, DIM_INK);
  text(weekdayName(weekday(now.year, now.month, now.day)), 492, 26, 3, 2, LIT_INK);
  std::string date = std::to_string(now.day) + " " + monthName(now.month);
  text(date.c_str(), 492, 54, 2, DIM_INK);
  rect(492, 80, 132, 1, GHOST);

  static const char *const BELL[] = { "...#...", "..###..", ".#####.", ".#####.", ".#####.", "#######", "...#..." };
  if (alarm_lit) {
    sprite(BELL, 7, 491, 93, 2, HOTH);
    sprite(BELL, 7, 493, 95, 2, HOTH);
    sprite(BELL, 7, 492, 94, 2, HOT);
  } else {
    sprite(BELL, 7, 492, 94, 2, GHOST);
  }
  if (!UpdateCheck_Newer().empty()) {  // a newer release exists (Settings > About has the details)
    static const char *const ARROW[] = { "..#..", ".###.", "#.#.#", "..#..", "..#.." };
    sprite(ARROW, 5, 412, 88, 2, HOT);
    text(T("NEW"), 428, 88, 2, DIM_INK);
  }
  text(clock_alarm.ringing() ? T("WAKE UP!") : "ALARM", 512, 96, 2, alarm_lit ? HOT_INK : GHOST_INK);
  std::string at = two(clock_alarm.hour) + ":" + two(clock_alarm.minute);
  seg(at.c_str(), 492, 120, 24, 40, 5, 5, clock_alarm.on ? HOT_INK : Ink{ DIM });
  drawBatteryBadge(now);
}

static void drawVolumeBar(int x, int y)
{
  int v = Radio_Volume();
  int end = text(T("VOL"), x, y, 2, LIT_INK) + 10;
  for (int i = 0; i < 20; i++) {
    bool on = v >= (i + 1) * 5;
    if (on) rect(end + i * 12 - 1, y - 1, 10, 16, HALO);
    rect(end + i * 12, y, 8, 14, on ? LIT : GHOST);
  }
}

static bool radio_world = false;

static void drawRadio(const DateTime &now)
{
  radio_world = false;
  int st = std::clamp(Radio_Station(), 0, settings::stationCount() - 1);
  const RadioStation &s = settings::station(st);
  RadioState rs = Radio_State();
  std::string gname = settings::group(s.group).name;
  str::upper(gname);

  if (theme::current() != theme::VFD) {
    if (theme::current() == theme::AMIGA) {
      if (!RetroPicture_Draw("radio_amiga") && !RetroWorld_Draw()) clear();
    } else clear(theme::current() == theme::C64 ? px::rgb(53, 40, 121) : 0);
    RadioFaceData f;
    f.channel = "CH " + two(st + 1); f.genre = gname; f.station = s.name; f.time = hhmm(now);
    f.playing = rs == RadioState::Playing; f.failed = rs == RadioState::Failed;
    f.station_index = st; f.station_count = settings::stationCount();
    f.show_volume = volume_shown_ms && (esp_timer_get_time() / 1000) - volume_shown_ms < VOLUME_SHOW_MS;
    f.volume = Radio_Volume(); f.volume_label = T("VOL");
    f.group = s.group; f.groups = settings::groupCount();
    for (int i = 0; i < f.groups; i++) { f.genres[i] = settings::group(i).key; str::upper(f.genres[i]); }
    switch (rs) {
      case RadioState::Off: f.line = T("STOPPED: TAP TO PLAY"); break;  // 20 machine cells fit beside the companion
      case RadioState::Connecting: f.line = std::string(T("CONNECTING")) + str::sub(std::string("..."), 0, (int)((esp_timer_get_time() / 1000) / 400 % 4)); break;
      case RadioState::Failed: f.line = T("NO SIGNAL: TAP AGAIN"); break;
      case RadioState::Playing: f.line = Radio_Title(); if (!f.line.length()) f.line = T("LIVE"); break;
    }
    radio_world = true;
    RadioFaces_Draw(f);
    return;
  }
  clear();
  text(("CH " + two(st + 1)).c_str(), 16, 10, 2, DIM_INK);
  text(gname.c_str(), 96, 10, 2, LIT_INK);
  text("STEREO", 440, 10, 2, rs == RadioState::Playing ? HOT_INK : GHOST_INK);
  text(hhmm(now).c_str(), 568, 10, 2, DIM_INK);

  bool slot = RadioFace_Slot();  // the companion left of the equalizer takes the right end of the name and dial
  int right = slot ? 336 : 400;
  char name[17];
  snprintf(name, sizeof(name), slot ? "%-13.13s" : "%-16s", s.name.c_str());
  text(name, 16, 36, 4, 3, { LIT, HALO, GHOST });

  // line under the name: volume while it changes, else what is playing
  if (volume_shown_ms && (esp_timer_get_time() / 1000) - volume_shown_ms < VOLUME_SHOW_MS) {
    drawVolumeBar(16, 78);
  } else {
    std::string line;
    Ink ink = DIM_INK;
    switch (rs) {
      case RadioState::Off: line = T("STOPPED · TAP TO PLAY"); break;
      case RadioState::Connecting: line = std::string(T("CONNECTING")) + str::sub(std::string("..."), 0, (int)((esp_timer_get_time() / 1000) / 400 % 4)); break;
      case RadioState::Failed:
        line = T("NO SIGNAL · TAP TO RETRY");
        ink = HOT_INK;
        break;
      case RadioState::Playing:
        line = Radio_Title();
        if (!line.length()) line = T("LIVE");
        break;
    }
    int w = textWidth(line.c_str(), 2), box = right + 12 - 16;
    clip(16, 70, right + 12, 100);
    if (w <= box) {
      text(line.c_str(), 16, 80, 2, ink);
    } else {
      int span = w + 60, off = (int)((esp_timer_get_time() / 1000) / 30 % span);
      text(line.c_str(), 16 - off, 80, 2, ink);
      text(line.c_str(), 16 - off + span, 80, 2, ink);
    }
    noClip();
  }

  // tuning dial with the needle on this station
  for (int x = 16; x <= right; x += 8) {
    bool major = (x - 16) % 64 == 0;
    rect(x, major ? 106 : 110, major ? 2 : 1, major ? 10 : 6, major ? DIM : GHOST);
  }
  int nx = 16 + st * (right - 16) / std::max(settings::stationCount() - 1, 1);
  rect(nx - 3, 100, 6, 22, HOTH);
  rect(nx - 1, 102, 2, 18, HOT);

  RadioFace_DrawSlot();
  RadioFace_DrawEq();

  // genre presets
  for (int i = 0; i < settings::groupCount(); i++) {
    int x = 16 + i * 87;
    bool cur = i == s.group;
    frame(x, 136, 83, 28, cur ? DIM : GHOST);
    std::string key = settings::group(i).key;
    str::upper(key);
    const char *n = key.c_str();
    text(n, x + 41 - textWidth(n, 2) / 2, 143, 2, cur ? LIT_INK : GHOST_INK);
  }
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
  cloudRow(t, 4, 40, 16, -6, 0.5f, 11, GHOST, DIM);
  cloudRow(t, 3, 48, 18, -2, 0.9f, 40, flash ? DIM : HALO, flash ? HOT : LIT);
}

static void sun(int cx, int cy, int rad, uint32_t t)
{
  for (int k = 0; k < 12; k++) {  // rays, turning slowly
    float a = k * M_PI / 6 + t * 0.00012f;
    int len = k % 2 ? 2 : 4;
    for (int d = rad + 3; d < rad + 3 + len; d++) put(cx + lroundf(cosf(a) * d), cy + lroundf(sinf(a) * d), DIM);
  }
  for (int r = -rad; r <= rad; r++) {
    // synthwave stripes, wider towards the bottom
    if (r > rad / 4 && ((r - rad / 4) % 3 == 1 || (r > rad / 2 && (r - rad / 4) % 3 == 2))) continue;
    for (int c = -rad; c <= rad; c++) {
      if (c * c + r * r <= rad * rad + rad) put(cx + c, cy + r, HOT);
    }
  }
}

static void stars(uint32_t t, int n)
{
  for (int i = 0; i < n; i++) {
    uint32_t h = hash32(i + 1);
    int c = h % SKY_C, r = (h >> 8) % SKY_R;
    uint32_t tw = (t / 400 + (h >> 16)) % 9;
    if (tw < 7) put(c, r, tw == 0 ? LIT : (i % 3 ? GHOST : DIM));
  }
  uint32_t ph = t % 11000;  // a shooting star every 11 s
  if (ph < 700) {
    uint32_t h = hash32(t / 11000);
    float p = ph / 700.0f;
    int c0 = 10 + h % 50, r0 = 2 + (h >> 8) % 6;
    for (int k = 0; k < 6; k++) {
      float q = p - k * 0.04f;
      if (q < 0) break;
      put(c0 + lroundf(q * 40), r0 + lroundf(q * 14), k == 0 ? HOT : DIM);
    }
  }
}

static void moon(int cx, int cy, int rad)
{
  for (int r = -rad; r <= rad; r++) {
    for (int c = -rad; c <= rad; c++) {
      if (c * c + r * r > rad * rad + rad) continue;
      int bc = c - rad / 2 - 1, br = r + rad / 3;  // the bite that makes it a crescent
      put(cx + c, cy + r, bc * bc + br * br <= rad * rad ? GHOST : LIT);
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
    put(c, r, LIT);
    if (streak) put(lroundf(x + slant), r - 1, DIM);
  }
}

static void snow(uint32_t t)
{
  for (int i = 0; i < 42; i++) {
    uint32_t h = hash32(i * 29 + 3);
    float y = 9 + wrap((h >> 8) % 25 + t * 3.2f / 1000.0f * (1 + (h >> 20) % 3 * 0.3f), 26);
    int c = lroundf((h % SKY_C) + sinf(t * 0.0012f + i) * 1.6f), r = (int)y;
    if (i % 3 == 0) {  // a big flake
      put(c, r, LIT);
      put(c - 1, r, DIM);
      put(c + 1, r, DIM);
      put(c, r - 1, DIM);
      put(c, r + 1, DIM);
    } else {
      put(c, r, i % 2 ? LIT : DIM);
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
    put(c, r, HOT);
    if (r == 20) {  // a short fork
      for (int k = 1; k < 6; k++) put(c + k, r + k, HOT);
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
      if (wrap(c + off + k * 7, 24) < len) put(c, r, k % 2 ? DIM : HALO);
    }
  }
}

static void drawSky(Sky s, bool day)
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
      cloudRow(t, 2, 40, 16, 13, 1.1f, 30, HALO, LIT);
      break;
    case Sky::Cloud:
      cloudRow(t, 4, 40, 16, 0, 0.5f, 11, GHOST, DIM);
      cloudRow(t, 3, 48, 18, 9, 0.9f, 40, HALO, LIT);
      cloudRow(t, 2, 44, 17, 18, 1.4f, 77, HALO, LIT);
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

  // matrix: unlit dots faint, lit ones with their glow
  for (int r = 0; r < SKY_R; r++) {
    for (int c = 0; c < SKY_C; c++) {
      uint16_t col = sky[r][c];
      if (col == LIT || col == HOT) rect(SKY_X + c * 4 - 1, r * 4 - 1, 5, 5, col == HOT ? HOTH : HALO);
    }
  }
  for (int r = 0; r < SKY_R; r++) {
    for (int c = 0; c < SKY_C; c++) {
      uint16_t col = sky[r][c];
      rect(SKY_X + c * 4, r * 4, 3, 3, col ? col : FAINT);
    }
  }
}

// Small icons for the next days, 9 dots wide.
static void skyIcon(Sky s, int x, int y)
{
  static const char *const SUN[] = { ".#..#..#.", "..#####..", "#.#####.#", "..#####..", ".#..#..#." };
  static const char *const PART[] = { "..#......", "#.###....", ".####.##.", "#.##....#", "..#######" };
  static const char *const CLOUD[] = { "...###...", ".##...##.", "#.......#", "#########", "........." };
  static const char *const FOG[] = { "#########", ".........", ".#######.", ".........", "#########" };
  static const char *const RAIN[] = { "...###...", ".##...##.", "#########", ".#..#..#.", "#..#..#.." };
  static const char *const SNOW[] = { "...###...", ".##...##.", "#########", ".#..#..#.", "...#..#.." };
  static const char *const STORM[] = { "...###...", ".##...##.", "#########", "....##...", "...##...." };
  const char *const *rows = CLOUD;
  uint16_t col = LIT;
  switch (s) {
    case Sky::Clear: rows = SUN; col = HOT; break;
    case Sky::PartCloud: rows = PART; break;
    case Sky::Fog: rows = FOG; break;
    case Sky::Drizzle:
    case Sky::Rain:
    case Sky::Shower: rows = RAIN; break;
    case Sky::Snow: rows = SNOW; break;
    case Sky::Storm: rows = STORM; break;
    default: break;
  }
  sprite(rows, 5, x, y, 2, col);
}

static int sky_force = -1;   // /cmd sky: preview a sky (Sky index), -1 = the real one
static bool sky_night = false;

static int64_t forecast_until = 0;  // tap on the weather page: the next days, for a while

static void drawWeather()
{
  WeatherNow w = Weather_Get();
  if (forecast_until && (esp_timer_get_time() / 1000) - forecast_until < 0) {
    const char *days[3];
    for (int i = 0; i < 3; i++) days[i] = w.next[i].weekday < 0 ? "--" : weekdayName(w.next[i].weekday);
    Forecast_Draw(w, days);
    return;
  }
  forecast_until = 0;
  if (theme::current() != theme::VFD) {
    WeatherFace f;
    f.weather = w; f.day = sky_force >= 0 ? !sky_night : w.day; f.sky = sky_force >= 0 ? (Sky)sky_force : w.valid ? w.sky : Sky::Unknown;
    f.condition = f.sky != Sky::Unknown ? Weather_SkyName(f.sky) : T("WAIT");
    for (int i = 0; i < 3; i++) f.days[i] = weekdayName(w.next[i].weekday);
    WeatherFaces_Draw(f);
    return;
  }
  clear();

  // temperature: two 7-segment cells, right aligned, the empty one ghosted
  char tbuf[6];
  if (w.valid) {
    snprintf(tbuf, sizeof(tbuf), "%2d", w.temp);
  } else {
    strcpy(tbuf, "--");
  }
  int end = seg(tbuf, 20, 22, 56, 92, 10, 10, { w.valid ? LIT : DIM, w.valid ? HALO : NONE, GHOST });
  int dx = end - 10 + 8;
  rect(dx, 20, 18, 18, HALO);
  rect(dx + 2, 22, 14, 14, LIT);
  rect(dx + 6, 26, 6, 6, BG);

  Sky s = sky_force >= 0 ? (Sky)sky_force : w.valid ? w.sky : Sky::Unknown;
  bool day = sky_force >= 0 ? !sky_night : w.day;
  const char *cond = s != Sky::Unknown ? Weather_SkyName(s) : T("WAIT");
  std::string hum = Percent(w.humidity);
  if (glyphCount(cond) <= 6) {
    // short sky name in big letters, humidity and wind beside it
    text(cond, 20, 132, 3, 2, LIT_INK);
    if (w.valid) {
      text((std::string(T("HUM ")) + hum).c_str(), 140, 126, 2, DIM_INK);
      text((std::string(T("WIND ")) + std::to_string(w.wind)).c_str(), 140, 150, 2, DIM_INK);
    }
  } else {
    // long name ("PARTLY CLOUDY") takes the line; humidity and wind go under it
    text(cond, 20, 126, 2, LIT_INK);
    if (w.valid) text((hum + "  " + std::to_string(w.wind) + (settings::fahrenheit() ? " MPH" : T(" KM/H"))).c_str(), 20, 150, 2, DIM_INK);
  }

  drawSky(s, day);

  for (int i = 0; i < 3; i++) {
    const WeatherDay &d = w.next[i];
    if (d.weekday < 0) continue;
    int x = 268 + i * 122;
    skyIcon(d.sky, x, 149);
    text(weekdayName(d.weekday), x + 26, 148, 2, DIM_INK);
    text((std::to_string(d.t_max) + "°").c_str(), x + 72, 148, 2, LIT_INK);
  }
}

static const int8_t COUNT_STEPS[] = { -1, 1, 5, 10 };
static const char *const COUNT_LABELS[] = { N_("-1 MIN"), N_("+1 MIN"), N_("+5 MIN"), N_("+10 MIN"), "RESET" };
static const char *countLabel(int i) { return i == 4 ? TCTX("count", "RESET") : T(COUNT_LABELS[i]); }

static void drawTimer()
{
  bool running = egg.phase() == Phase::Running, done = egg.phase() == Phase::Done;

  int32_t left_s = (eggLeftMs() + 999) / 1000;
  bool show = egg.phase() != Phase::Paused || blinkOn(400);
  Ink big = done ? Ink{ HOT, HOTH, GHOST } : Ink{ LIT, HALO, GHOST };
  if (!show || (done && !blinkOn(300))) big = Ink{ GHOST, NONE, GHOST };
  std::string digits = mss(left_s);
  if (digits.length() < 5) digits = " " + digits;
  if (theme::current() != theme::VFD) {
    TimerFace f;
    f.digits = digits;
    f.title = T("TIMER");
    f.launch_ms = done ? (uint32_t)((esp_timer_get_time() / 1000) - egg.doneMs()) : 0;
    f.setting = std::string(T("SET ")) + mss(egg.setS());
    f.running = running; f.paused = egg.phase() == Phase::Paused; f.done = done;
    f.visible = show && (!done || blinkOn(300));
    f.state = running ? T("RUNNING") : f.paused ? T("PAUSED") :
              done ? T("TIME'S UP!") : egg.setS() ? T("TAP: START") : T("PICK A TIME");
    int32_t total = std::max<int32_t>(1, egg.setS() * 1000);
    f.progress = egg.phase() == Phase::Idle ? 0 : done ? 604 : std::clamp((int)(604 * (1 - (float)eggLeftMs()/total)),0,604);
    for (int i=0;i<5;i++) f.buttons[i] = countLabel(i);
    if (TimerFaces_Draw(f)) return;
  }
  clear();
  seg(digits.c_str(), 20, 12, 70, 100, 12, 12, big);
  Rocket_Draw(done, done ? (uint32_t)((esp_timer_get_time() / 1000) - egg.doneMs()) : 0);

  text(T("TIMER"), 470, 16, 3, 2, LIT_INK);
  text((std::string(T("SET ")) + mss(egg.setS())).c_str(), 470, 50, 2, DIM_INK);
  const char *l1 = egg.setS() ? T("TAP: START") : T("PICK A TIME");
  Ink ink = GHOST_INK;
  if (running) {
    l1 = T("RUNNING");
    ink = LIT_INK;
  } else if (egg.phase() == Phase::Paused) {
    l1 = T("PAUSED");
    ink = DIM_INK;
  } else if (done) {
    l1 = T("TIME'S UP!");
    ink = HOT_INK;
  }
  text(l1, 470, 84, 2, ink);

  // progress
  int32_t total = std::max<int32_t>(1, egg.setS() * 1000);
  int w = 604, fill = egg.phase() == Phase::Idle ? 0 : done ? w : std::clamp((int)(w * (1 - (float)eggLeftMs() / total)), 0, w);
  rect(20, 122, w, 4, GHOST);
  if (fill > 0) {
    rect(19, 121, fill + 2, 6, HOTH);
    rect(20, 122, fill, 4, HOT);
  }

  for (int i = 0; i < 5; i++) {
    int x = 16 + i * 122;
    const char *n = countLabel(i);
    frame(x, 136, 116, 28, i == 4 ? GHOST : DIM);
    text(n, x + 58 - textWidth(n, 2) / 2, 143, 2, i == 4 ? DIM_INK : LIT_INK);
  }
}

// ---------------------------------------------------------------------------------------------------------------------
// Interface
// ---------------------------------------------------------------------------------------------------------------------

void Gadget_Begin(uint16_t *canvas, I2cMasterBus *bus, void (*amp)(bool))
{
  vfd::begin(canvas);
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

void Gadget_Render(const DateTime &now)
{
  switch (state.mode) {
    case Mode::Clock: drawClock(now); break;
    case Mode::Radio: drawRadio(now); break;
    case Mode::Weather: drawWeather(); break;
    case Mode::Timer: drawTimer(); break;
    case Mode::Aquarium: {
      WeatherNow w = Weather_Get();
      std::string corner = hhmm(now);
      if (w.valid) corner += "  " + std::to_string(w.temp) + "°";
      Fishtank_Draw(corner.c_str());
      break;
    }
    case Mode::Snow: Snowglobe_Draw(hhmm(now).c_str()); break;
    case Mode::Fire: Fireplace_Draw(hhmm(now).c_str()); break;
    case Mode::Sea: Seaside_Draw(hhmm(now).c_str()); break;
    case Mode::Study: Study_Draw(hhmm(now).c_str()); break;
    case Mode::Wave: Wave_Draw(hhmm(now).c_str()); break;
    case Mode::Lava: Lava_Draw(""); break;
    case Mode::Hourglass: Hourglass_Draw(""); break;
    case Mode::Settings: SettingsUi_Draw(); break;
    case Mode::Tools:
    case Mode::Play:
      if (Apps_Count(state.mode) > 0) Apps_DrawMenu(state.mode);
      else state.mode = Mode::Clock, state.dirty = true;  // /page play while no app is there
      break;
    case Mode::App: Apps_Draw(now); break;
    default: break;
  }
  // volume bar over the other pages while it changes (the radio page has it in its title line)
  if (state.mode != Mode::Radio && volume_shown_ms && (esp_timer_get_time() / 1000) - volume_shown_ms < VOLUME_SHOW_MS) {
    rect(140, 62, 360, 46, BG);
    frame(140, 62, 360, 46, DIM);
    drawVolumeBar(158, 78);
  }
  bool full = state.mode == Mode::App && Apps_FullScreen();  // the lamp is one color all over
  if (state.mode != Mode::Hourglass && !full) theme::decorate();
  if (bannerOn() && !clock_alarm.ringing() && !full) ClockFaces_Banner(T(banner.text()));  // the hourglass stands alone on black, no machine border
  if (state.mode == Mode::Radio && radio_world) RadioFaces_Border();
}

static uint32_t frameMsBase(Mode m);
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
