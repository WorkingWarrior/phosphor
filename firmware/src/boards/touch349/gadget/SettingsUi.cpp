#ifdef BOARD_TOUCH349

#include "SettingsUi.h"
#include <math.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "../../../core/Str.h"
#include <esp_log.h>
#include <algorithm>
#include <atomic>
#include <new>
#include <esp_timer.h>
#include "../../../core/HttpGet.h"
#include "../../../core/Prefs.h"
#include "../../../core/Wifi.h"
#include "../../../core/net.h"
#include "../../../core/Board.h"
#include "../../../core/state.h"
#include "../../../core/UpdateCheck.h"
#include "Gadget.h"
#include "../../../app/settings/Settings.h"
#include "Theme.h"
#include "../../../app/settings_menu.h"
#include "../../../model/views.h"
#include "../../../ui/screens/settings_screen.h"

// ---------------------------------------------------------------------------------------------------------------------
// Items and texts
// ---------------------------------------------------------------------------------------------------------------------

enum Item : uint8_t { THEME, CLOCK, UNITS, LANG, BRIGHT, CITY, CYCLE, HOLIDAYS, NIGHT, PAGES, HELP, WIFI, ABOUT, ITEM_COUNT };

struct ItemText {
  const char *en;       // in the list
  const char *what_en;  // above the value
};

static const ItemText ITEMS[ITEM_COUNT] = {
  { N_("THEME"), N_("LOOK OF EVERY PAGE") },
  { N_("CLOCK"), N_("CLOCK STYLE") },
  { N_("UNITS"), N_("TEMPERATURE") },
  { N_("LANGUAGE"), N_("TEXT ON SCREEN") },
  { N_("BRIGHTNESS"), N_("SCREEN LIGHT") },
  { N_("CITY"), N_("WEATHER AND TIME ZONE") },
  { N_("AUTO PAGE"), N_("AMBIENT PAGES TURN BY THEMSELVES") },
  { N_("HOLIDAYS"), N_("WINTER LIGHTS ON THE SNOW PAGE") },
  { N_("NIGHT DIM"), N_("SCREEN DIMS AT NIGHT") },
  { N_("PAGES"), N_("TAP THE NAME: SHOW OR HIDE") },
  { N_("HELP"), nullptr },
  { N_("WI-FI"), nullptr },
  { N_("ABOUT"), nullptr },
};

// The tutorial, one screen per page of it. Lines fit the panel (33 glyphs at size 2).
struct HelpPage {
  const char *title;
  const char *en[4];
};

static const HelpPage HELP_PAGES[] = {
  { N_("GESTURES"),
    { N_("SWIPE LEFT/RIGHT: NEXT PAGE"), N_("SWIPE UP/DOWN: VOLUME"), N_("TAP OR HOLD THINGS ON SCREEN"), N_("IN AN APP: SWIPE SIDEWAYS = BACK") } },
  { N_("CLOCK"),
    { N_("TAP THE BELL: ALARM ON/OFF"), N_("TAP ALARM HOURS: +1 HOUR"), N_("TAP ALARM MINUTES: +5 MIN"), N_("HOLD: ALARM ON/OFF") } },
  { N_("RADIO"),
    { N_("TAP: PLAY / STOP"), N_("GENRE KEY: PLAY, AGAIN: NEXT"), N_("HOLD THE EQUALIZER: NEW LOOK"), N_("HOLD THE DANCERS: CHANGE") } },
  { N_("TIMERS"),
    { N_("TAP: START / PAUSE"), N_("HOLD: RESET"), N_("TIMER KEYS: ADD MINUTES"), N_("HOURGLASS: TILT TO POUR") } },
  { N_("SCENES"),
    { N_("FISH TANK: TAP TO FEED"), N_("FIREPLACE: TAP, CAT WAKES"), N_("LIGHTHOUSE: TAP, BIG WAVE"), N_("LAVA LAMP: TAP, NEW COLORS") } },
  { N_("MORE SCENES"),
    { N_("SNOW: TAP OR SHAKE TO STIR"), N_("SNOW: HOLD FOR THE GLOBE"), N_("SHIP: TAP THE WATER"), N_("TILT: WATER AND SAND MOVE") } },
  { N_("TOOLS"),
    { N_("TAP A TILE: OPEN THE APP"), N_("SWIPE LEFT/RIGHT: BACK TO TILES"), N_("LEVEL: TAP SETS ZERO, HOLD CLEARS"), N_("COIN: TAP OR SHAKE TO FLIP") } },
  { N_("MORE TOOLS"),
    { N_("BREATHE: TAP START, HOLD BEEP"), N_("SCORE: TAP +1, HOLD -1"), N_("LAMP: TAP COLOR, UP/DOWN LIGHT"), N_("SETTINGS > PAGES: HIDE PAGES") } },
  { N_("PLAY"),
    { N_("KEEPER: TAP A LANE, SAVE SHIPS"), N_("TAP LIGHTS THAT LANE AT ONCE"), N_("HOLD: PAUSE. NO SWIPES IN PLAY"), N_("PAUSE/TITLE: SWIPE SIDEWAYS=BACK") } },
  { N_("MORE PLAY"),
    { N_("21: 10 HANDS, MOST WINS TAKES IT"), N_("KNOCK ONCE: STAND, TWICE: HIT"), N_("RUNNER: TOP JUMPS, BOTTOM DUCKS"), N_("SWIPE SIDEWAYS: BACK TO TILES") } },
  { N_("BUTTONS"),
    { N_("BOOT: BRIGHTNESS"), N_("HOLD BOOT 5 S: NEW WI-FI"), N_("PWR: SCREEN ON/OFF"), N_("WI-FI VIEW: HOLD = NEW WI-FI") } },
};
static constexpr int HELP_COUNT = sizeof(HELP_PAGES) / sizeof(HELP_PAGES[0]);

// Cities for the list, west to east, so stepping through them walks the time zones.
struct City {
  const char *name;
  float lat, lon;
};

static const City CITIES[] = {
  { "Honolulu", 21.31f, -157.86f },     { "Anchorage", 61.22f, -149.90f },   { "Vancouver", 49.28f, -123.12f },
  { "San Francisco", 37.77f, -122.42f }, { "Seattle", 47.61f, -122.33f },     { "Los Angeles", 34.05f, -118.24f },
  { "Phoenix", 33.45f, -112.07f },      { "Denver", 39.74f, -104.99f },      { "Mexico City", 19.43f, -99.13f },
  { "Dallas", 32.78f, -96.80f },        { "Houston", 29.76f, -95.37f },      { "Chicago", 41.88f, -87.63f },
  { "Miami", 25.76f, -80.19f },         { "Toronto", 43.65f, -79.38f },      { "Lima", -12.05f, -77.04f },
  { "Bogota", 4.71f, -74.07f },         { "New York", 40.71f, -74.01f },     { "Boston", 42.36f, -71.06f },
  { "Santiago", -33.45f, -70.67f },     { "Buenos Aires", -34.60f, -58.38f }, { "Sao Paulo", -23.55f, -46.63f },
  { "Rio de Janeiro", -22.91f, -43.17f }, { "Reykjavik", 64.15f, -21.94f },  { "Lisbon", 38.72f, -9.14f },
  { "Dublin", 53.35f, -6.26f },         { "Madrid", 40.42f, -3.70f },        { "London", 51.51f, -0.13f },
  { "Paris", 48.86f, 2.35f },           { "Lagos", 6.52f, 3.38f },           { "Brussels", 50.85f, 4.35f },
  { "Amsterdam", 52.37f, 4.90f },       { "Rome", 41.90f, 12.50f },          { "Berlin", 52.52f, 13.40f },
  { "Vienna", 48.21f, 16.37f },         { "Stockholm", 59.33f, 18.07f },     { "Warsaw", 52.23f, 21.01f },
  { "Athens", 37.98f, 23.73f },         { "Helsinki", 60.17f, 24.94f },      { "Johannesburg", -26.20f, 28.05f },
  { "Istanbul", 41.01f, 28.98f },       { "Kyiv", 50.45f, 30.52f },          { "Cairo", 30.04f, 31.24f },
  { "Ankara", 39.93f, 32.86f },         { "Nairobi", -1.29f, 36.82f },       { "Moscow", 55.76f, 37.62f },
  { "Riyadh", 24.71f, 46.68f },         { "Tehran", 35.69f, 51.39f },        { "Dubai", 25.20f, 55.27f },
  { "Karachi", 24.86f, 67.01f },        { "Mumbai", 19.08f, 72.88f },        { "Delhi", 28.61f, 77.21f },
  { "Bangalore", 12.97f, 77.59f },      { "Dhaka", 23.81f, 90.41f },         { "Bangkok", 13.76f, 100.50f },
  { "Singapore", 1.35f, 103.82f },      { "Jakarta", -6.21f, 106.85f },      { "Hong Kong", 22.32f, 114.17f },
  { "Perth", -31.95f, 115.86f },        { "Beijing", 39.90f, 116.41f },      { "Manila", 14.60f, 120.98f },
  { "Shanghai", 31.23f, 121.47f },      { "Taipei", 25.03f, 121.57f },       { "Seoul", 37.57f, 126.98f },
  { "Tokyo", 35.68f, 139.69f },         { "Melbourne", -37.81f, 144.96f },   { "Sydney", -33.87f, 151.21f },
  { "Auckland", -36.85f, 174.76f },
};
static constexpr int CITY_COUNT = sizeof(CITIES) / sizeof(CITIES[0]);

// ---------------------------------------------------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------------------------------------------------

static Prefs prefs;
static bool prefs_open = false;
static int sel = 0;       // selected item
static int help_page = 0;
static int page_sel = 1;  // PAGES item: the page the arrows picked (index in Gadget_Page*, 0 = the clock)
static int cycle_min = -1;  // -1 = not read yet
static int xmas = -1;       // holidays: 0 = by the date, 1 = always, 2 = never; -1 = not read yet

static int city_idx = -1;          // city picked from the list, -1 = the saved one
static int64_t wifi_confirm_until = 0;  // "hold again to forget Wi-Fi" is waiting for the second hold until then
static int64_t city_save_at = 0;  // when to save it (stepping stopped), 0 = nothing pending

enum class Look : uint8_t { Idle, Running, Found, Failed };
// The lookup runs in its own task (F-05). It writes only its own result object and hands it over by pointer
// (release); the UI task takes it in SettingsUi_Tick (acquire), and everything below is the UI task's. A result whose
// generation is older than look_gen (the user picked a city from the list meanwhile) is dropped, so a late answer
// never overrides that choice. look_inflight keeps a second task from starting before the first has handed over.
struct LookResult {
  uint32_t gen;
  bool ok;
  std::string city;
  float lat, lon;
};
static std::atomic<LookResult *> look_result{ nullptr };
static std::atomic<bool> look_inflight{ false };
static uint32_t look_gen = 0;
static Look look = Look::Idle;
static int64_t look_done_ms = 0;
static bool look_saved = false;
static std::string look_city;
static float look_lat = 0, look_lon = 0;
static constexpr uint32_t NOTE_MS = 4000;  // "found" / "not found" stays this long

static void openPrefs()
{
  if (prefs_open) return;
  prefs.begin("ui", false);
  prefs_open = true;
}

int SettingsUi_CycleMin()
{
  if (cycle_min < 0) {
    openPrefs();
    cycle_min = prefs.getUChar("cycle", 0);
  }
  return cycle_min;
}

static int xmasMode()
{
  if (xmas < 0) {
    openPrefs();
    xmas = prefs.getUChar("xmas", 0);
  }
  return xmas;
}

void SettingsUi_SetHolidays(int mode)
{
  xmas = std::clamp(mode, 0, 2);
  openPrefs();
  prefs.putUChar("xmas", xmas);
}

bool SettingsUi_Holidays()
{
  int m = xmasMode();
  if (m) return m == 1;
  time_t t = time(nullptr);
  if (t < 1700000000) return false;  // clock not set yet
  struct tm tm;
  localtime_r(&t, &tm);
  return tm.tm_mon == 11 || (tm.tm_mon == 0 && tm.tm_mday <= 6);  // Dec 1 - Jan 6
}

static void apply(const std::string &lines)
{
  std::string err;
  if (!settings::apply(lines, err)) ESP_LOGW("settings", "%s", err.c_str());
}

// ---------------------------------------------------------------------------------------------------------------------
// City: from the list, or found by the IP address (ip-api.com, plain HTTP, no key)
// ---------------------------------------------------------------------------------------------------------------------

static bool jsonText(const std::string &b, const char *key, std::string &out)
{
  std::string k = std::string("\"") + key + "\":\"";
  size_t i = b.find(k);
  if (i == std::string::npos) return false;
  i += k.size();
  size_t j = b.find('"', i);
  if (j == std::string::npos) return false;
  out = str::sub(b, i, j);
  return out.length() > 0;
}

static bool jsonNumber(const std::string &b, const char *key, float &out)
{
  std::string k = std::string("\"") + key + "\":";
  size_t i = b.find(k);
  if (i == std::string::npos) return false;
  out = (float)atof(b.c_str() + i + k.size());
  return true;
}

static void lookupTask(void *arg)
{
  LookResult *r = new (std::nothrow) LookResult{ (uint32_t)(uintptr_t)arg, false, std::string(), 0, 0 };
  if (r) {
    std::string raw;
    if (Http_Get("http://ip-api.com/json/?fields=status,city,lat,lon", raw, 6000) == 200) {
      const std::string &b = raw;
      r->ok = b.find("\"success\"") != std::string::npos && jsonText(b, "city", r->city) && jsonNumber(b, "lat", r->lat) &&
              jsonNumber(b, "lon", r->lon);
    }
    delete look_result.exchange(r, std::memory_order_acq_rel);  // an untaken older result cannot exist; be safe anyway
  }
  look_inflight.store(false, std::memory_order_release);
  vTaskDelete(nullptr);
}

// UI task: take a finished lookup.
static void takeLookup()
{
  LookResult *r = look_result.exchange(nullptr, std::memory_order_acquire);
  if (!r) {
    if (look == Look::Running && !look_inflight.load(std::memory_order_acquire) && !look_result.load(std::memory_order_acquire)) {
      look = Look::Failed;  // the task could not allocate its result
      look_done_ms = (esp_timer_get_time() / 1000);
    }
    return;
  }
  if (r->gen == look_gen && look == Look::Running) {
    look_city = r->city;
    look_lat = r->lat;
    look_lon = r->lon;
    look_saved = false;
    look_done_ms = (esp_timer_get_time() / 1000);
    look = r->ok ? Look::Found : Look::Failed;
    state.dirty = true;
  }
  delete r;
}

static void startLookup()
{
  if (look == Look::Running || look_inflight.load(std::memory_order_acquire)) return;
  if (!Net_Connected()) {
    look = Look::Failed;
    look_done_ms = (esp_timer_get_time() / 1000);
    return;
  }
  city_save_at = 0;
  city_idx = -1;
  look = Look::Running;
  look_inflight.store(true, std::memory_order_relaxed);
  if (xTaskCreatePinnedToCore(lookupTask, "iplookup", 6144, (void *)(uintptr_t)look_gen, 1, nullptr, 0) != pdPASS) {
    look_inflight.store(false, std::memory_order_relaxed);
    look = Look::Failed;
    look_done_ms = (esp_timer_get_time() / 1000);
  }
}

static int nearestCity()
{
  std::string cur = settings::city();
  for (int i = 0; i < CITY_COUNT; i++) {
    if (!strcasecmp(cur.c_str(), CITIES[i].name)) return i;
  }
  float lon = settings::lon(), lat = settings::lat(), best = 1e9;
  int bi = 0;
  for (int i = 0; i < CITY_COUNT; i++) {
    float d = fabsf(CITIES[i].lon - lon) + 0.5f * fabsf(CITIES[i].lat - lat);
    if (d < best) best = d, bi = i;
  }
  return bi;
}

static std::string cityLine(const char *name, float lat, float lon)
{
  return std::string("city=") + name + "\nlat=" + str::fmt("%.4f", lat) + "\nlon=" + str::fmt("%.4f", lon) + "\n";
}

void SettingsUi_Tick()
{
  takeLookup();
  if (city_save_at && ((esp_timer_get_time() / 1000) - city_save_at) >= 0) {
    city_save_at = 0;
    const City &c = CITIES[city_idx];
    apply(cityLine(c.name, c.lat, c.lon));
    city_idx = -1;
  }
  if (look == Look::Found && !look_saved) {
    look_saved = true;
    apply(cityLine(look_city.c_str(), look_lat, look_lon));
  }
}

static bool wifiConfirming() { return wifi_confirm_until && (wifi_confirm_until - (esp_timer_get_time() / 1000)) > 0; }

bool SettingsUi_Busy()
{
  return wifiConfirming() || look == Look::Running || ((look == Look::Found || look == Look::Failed) && (esp_timer_get_time() / 1000) - look_done_ms < NOTE_MS + 200);
}

// ---------------------------------------------------------------------------------------------------------------------
// Changing values
// ---------------------------------------------------------------------------------------------------------------------

static void change(int dir)
{
  switch (sel) {
    case THEME: theme::set((theme::Id)((theme::current() + dir + theme::COUNT) % theme::COUNT)); break;
    case CLOCK: apply(settings::h24() ? "h24=0\n" : "h24=1\n"); break;
    case UNITS: apply(settings::fahrenheit() ? "unit=c\n" : "unit=f\n"); break;
    case LANG: {
      const int n = (int)lang::Id::COUNT;
      apply((std::string("lang=") + lang::data((lang::Id)(((int)settings::language() + dir + n) % n)).code + "\n").c_str());
      break;
    }
    case BRIGHT: {
      int b = board().brightness();
      if (b < 0) break;
      board().setBrightness(app::settings_menu::brightnessStep(b, dir), false);  // the panel shows the level; no overlay
      break;
    }
    case CITY:
      if (city_idx < 0) city_idx = nearestCity();
      city_idx = (city_idx + dir + CITY_COUNT) % CITY_COUNT;
      city_save_at = (esp_timer_get_time() / 1000) + 1500;  // save (and fetch the weather) once the stepping stops
      look = Look::Idle;
      look_gen++;  // a lookup still running is now stale: its answer is dropped
      break;
    case CYCLE: {
      cycle_min = app::settings_menu::cycleStep(SettingsUi_CycleMin(), dir);
      openPrefs();
      prefs.putUChar("cycle", cycle_min);
      break;
    }
    case HOLIDAYS: SettingsUi_SetHolidays((xmasMode() + dir + 3) % 3); break;
    case NIGHT: apply(("night=" + std::to_string((settings::nightMode() + dir + settings::NIGHT_MODES) % settings::NIGHT_MODES) + "\n").c_str()); break;
    case PAGES: page_sel = (page_sel + dir + Gadget_PageCount()) % Gadget_PageCount(); break;
    case HELP: help_page = (help_page + dir + HELP_COUNT) % HELP_COUNT; break;
    default: return;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
// The view (ui/screens/settings_screen draws it)
// ---------------------------------------------------------------------------------------------------------------------

static_assert(model::SettingsView::ROWS == app::settings_menu::ROWS, "settings list rows");

static void valueView(model::SettingsView &v)
{
  using NoteInk = model::SettingsView::NoteInk;
  v.panel = model::SettingsView::Panel::Value;
  v.what = T(ITEMS[sel].what_en);
  switch (sel) {
    case THEME: v.value = theme::def().name; break;
    case CLOCK: v.value = settings::h24() ? T("24 HOUR") : T("12 HOUR"); break;
    case UNITS:
      v.value = settings::fahrenheit() ? "°F" : "°C";
      v.note = settings::fahrenheit() ? "FAHRENHEIT" : T("CELSIUS");
      break;
    case LANG: v.value = Lang().name; break;
    case BRIGHT: {
      int b = board().brightness();
      v.value = b < 0 ? std::string("-") : std::to_string(b) + "%";
      v.meter = b;
      break;
    }
    case CITY:
      v.value = city_idx >= 0 ? CITIES[city_idx].name : settings::city().c_str();
      if (look == Look::Running) v.note = T("LOOKING UP..."), v.note_ink = NoteInk::Hot;
      else if (look == Look::Found && (esp_timer_get_time() / 1000) - look_done_ms < NOTE_MS) v.note = T("FOUND BY YOUR IP");
      else if (look == Look::Failed && (esp_timer_get_time() / 1000) - look_done_ms < NOTE_MS) v.note = T("NOT FOUND, TRY THE LIST");
      else v.note = T("TAP THE NAME: FIND ME BY IP");
      break;
    case CYCLE: {
      int m = SettingsUi_CycleMin();
      v.value = m ? std::to_string(m) + T(" MIN") : std::string(T("OFF"));
      break;
    }
    case PAGES: {
      page_sel = std::clamp(page_sel, 0, Gadget_PageCount() - 1);
      v.value = Gadget_PageName(page_sel);
      bool shown = Gadget_PageShown(page_sel);
      v.note = !Gadget_PageCanHide(page_sel) ? T("ALWAYS SHOWN") : shown ? T("SHOWN") : T("HIDDEN");
      v.note_ink = shown ? NoteInk::Lit : NoteInk::Hot;
      break;
    }
    case HOLIDAYS: {
      static const char *const EN[] = { N_("BY DATE"), N_("ALWAYS"), N_("OFF") };
      v.value = T(EN[xmasMode()]);
      if (xmasMode() == 0) v.note = T("DEC 1 - JAN 6");
      break;
    }
    case NIGHT: {
      int a, b;
      if (!settings::nightWindow(settings::nightMode(), a, b)) {
        v.value = T("OFF");
      } else {
        char w[48];
        snprintf(w, sizeof(w), "%02d:%02d-%02d:%02d", a / 60, a % 60, b / 60, b % 60);
        v.value = w;
        char n[32];
        snprintf(n, sizeof(n), T("SCREEN TO %d%%"), settings::nightDimPct());
        v.note = n;
      }
      break;
    }
    default: break;
  }
}

void SettingsUi_View(model::SettingsView &v)
{
  v.count = ITEM_COUNT;
  v.sel = sel;
  v.top = app::settings_menu::listTop(sel, ITEM_COUNT);
  for (int r = 0; r < model::SettingsView::ROWS; r++) v.rows[r] = T(ITEMS[v.top + r].en);
  if (sel == HELP) {
    const HelpPage &h = HELP_PAGES[help_page];
    v.panel = model::SettingsView::Panel::Lines;
    v.title = T(h.title);
    v.corner = std::to_string(help_page + 1) + "/" + std::to_string(HELP_COUNT);
    for (int i = 0; i < 4; i++) v.lines[i] = T(h.en[i]);
  } else if (sel == WIFI) {
    bool up = Net_Connected();
    v.panel = model::SettingsView::Panel::Lines;
    v.title = up ? T("SCAN FOR SETTINGS") : T("NETWORK");
    v.lines[0] = up ? Wifi_Ssid() : std::string(T("NOT CONNECTED"));
    v.lines[1] = up ? Net_Ip() : std::string();
    v.lines[2] = up ? T("SIGNAL ") + std::to_string(Net_Rssi()) + " DBM" : std::string();
    v.lines[3] = T("HOLD: NEW WI-FI");
    v.first_lit = true;
    if (up) v.qr = "http://" + v.lines[1] + "/settings";  // the IP: Android often cannot resolve .local
  } else if (sel == ABOUT) {
    v.panel = model::SettingsView::Panel::Lines;
    v.title = T("ABOUT");
    v.first_lit = true;
    std::string host = state.name + ".local/settings";
    v.lines[0] = "PHOSPHOR " FW_VERSION;
    if (!UpdateCheck_Newer().empty()) {  // a newer release is out: say so, with where to get it (the device never installs it)
      v.lines[1] = std::string(T("NEW: ")) + UpdateCheck_Newer();
      v.lines[2] = UpdateCheck_Site();
      v.lines[3] = host;
    } else {
      v.lines[1] = T("MORE ON YOUR PHONE:");
      v.lines[2] = host;
      v.lines[3] = "github.com/melihkoray/phosphor";
    }
  } else {
    valueView(v);
  }
}

const char *SettingsUi_Alert() { return sel == WIFI && wifiConfirming() ? T("HOLD AGAIN: FORGET WI-FI + SETUP") : nullptr; }

// ---------------------------------------------------------------------------------------------------------------------
// Touch
// ---------------------------------------------------------------------------------------------------------------------

void SettingsUi_Step(int dir)
{
  sel = std::clamp(sel + dir, 0, ITEM_COUNT - 1);
}

// Same path as holding BOOT for 5 s: notice, then forget the network and open the setup portal.
void SettingsUi_Hold()
{
  if (sel != WIFI) return;
  if (!wifiConfirming()) {
    wifi_confirm_until = (esp_timer_get_time() / 1000) + 5000;
    return;
  }
  wifi_confirm_until = 0;
  board().setDisplayOn(true);
  board().showNotice(T("Resetting Wi-Fi"), T("The setup network will open"));
  vTaskDelay(pdMS_TO_TICKS(1500));
  Net_ResetWifi();
}

void SettingsUi_Select(int item, int page)
{
  sel = std::clamp(item, 0, ITEM_COUNT - 1);
  help_page = std::clamp(page, 0, HELP_COUNT - 1);
}

void SettingsUi_Tap(int x, int y)
{
  using app::settings_menu::Tap;
  ui::screens::SettingsGeometry g = ui::screens::settingsLayout();
  const app::settings_menu::Layout l = { g.list_right, g.row_y, g.row_h, g.panel_mid, g.zone_l, g.zone_r };
  app::settings_menu::TapResult r = app::settings_menu::tap(l, sel, ITEM_COUNT, x, y, sel == HELP, sel == WIFI || sel == ABOUT);
  switch (r.what) {
    case Tap::Row: sel = r.item; break;
    case Tap::Back: change(-1); break;
    case Tap::Next: change(1); break;
    case Tap::Value:
      if (sel == CITY) startLookup();
      else if (sel == PAGES) Gadget_PageSetShown(page_sel, !Gadget_PageShown(page_sel));
      else change(1);
      break;
    case Tap::None: break;
  }
}

#endif
