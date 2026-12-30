// The settings page's items, values and their effects (from SettingsUi.cpp, GUI refactor stage 4): the rules they
// step by are settings_menu.cpp; ui/screens/settings_screen draws the view. Device state comes through model::host().

#include "settings_menu.h"
#include <cstdio>
#include <algorithm>
#include "host.h"
#include "ui_model.h"
#include "views.h"
#include "../app/city_lookup.h"
#include "../app/lang/Lang.h"
#include "../app/settings/Settings.h"
#include "../app/ui_prefs.h"

namespace model::settings_menu {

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

// ---------------------------------------------------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------------------------------------------------

static int sel = 0;       // selected item
static int help_page = 0;
static int page_sel = 1;  // PAGES item: the page the arrows picked (index in pages::listedName(), 0 = the clock)
static int city_idx = -1;          // city picked from the list, -1 = the saved one
static int64_t wifi_confirm_until = 0;  // "hold again to forget Wi-Fi" is waiting for the second hold until then
static int64_t city_save_at = 0;  // when to save it (stepping stopped), 0 = nothing pending

static constexpr uint32_t NOTE_MS = 4000;  // "found" / "not found" stays this long

int cycleMin() { return app::ui_prefs::cycleMin(); }
void setHolidays(int mode) { app::ui_prefs::setHolidays(mode); }
bool holidays() { return app::ui_prefs::holidaysNow(); }

static void apply(const std::string &lines) { settings::applyOrWarn(lines); }

// ---------------------------------------------------------------------------------------------------------------------
// City: from the list (app/city_lookup.h), or found by the IP address
// ---------------------------------------------------------------------------------------------------------------------

using app::city::Look;
static int64_t nowMs() { return host().now_ms(); }

static void startLookup()
{
  if (app::city::start(host().net_up(), nowMs())) {
    city_save_at = 0;
    city_idx = -1;
  }
}

void tick()
{
  if (app::city::take(nowMs())) host().changed();
  if (city_save_at && (nowMs() - city_save_at) >= 0) {
    city_save_at = 0;
    const app::city::City &c = app::city::at(city_idx);
    apply(app::city::line(c.name, c.lat, c.lon));
    city_idx = -1;
  }
  std::string city;
  float lat, lon;
  if (app::city::takeFound(city, lat, lon)) apply(app::city::line(city.c_str(), lat, lon));
}

static bool wifiConfirming() { return wifi_confirm_until && (wifi_confirm_until - nowMs()) > 0; }

bool busy()
{
  Look look = app::city::look();
  return wifiConfirming() || look == Look::Running ||
         ((look == Look::Found || look == Look::Failed) && nowMs() - app::city::doneMs() < NOTE_MS + 200);
}

// ---------------------------------------------------------------------------------------------------------------------
// Changing values
// ---------------------------------------------------------------------------------------------------------------------

static void change(int dir)
{
  switch (sel) {
    case THEME: host().theme_step(dir); break;
    case CLOCK: apply(settings::h24() ? "h24=0\n" : "h24=1\n"); break;
    case UNITS: apply(settings::fahrenheit() ? "unit=c\n" : "unit=f\n"); break;
    case LANG: {
      const int n = (int)lang::Id::COUNT;
      apply((std::string("lang=") + lang::data((lang::Id)(((int)settings::language() + dir + n) % n)).code + "\n").c_str());
      break;
    }
    case BRIGHT: {
      int b = host().brightness();
      if (b < 0) break;
      host().set_brightness(brightnessStep(b, dir), false);  // the panel shows the level; no overlay
      break;
    }
    case CITY:
      if (city_idx < 0) city_idx = app::city::nearest(settings::city(), settings::lat(), settings::lon());
      city_idx = (city_idx + dir + app::city::count()) % app::city::count();
      city_save_at = nowMs() + 1500;  // save (and fetch the weather) once the stepping stops
      app::city::drop();  // a lookup still running is now stale: its answer is dropped
      break;
    case CYCLE: {
      app::ui_prefs::setCycleMin(cycleStep(app::ui_prefs::cycleMin(), dir));
      break;
    }
    case HOLIDAYS: app::ui_prefs::setHolidays((app::ui_prefs::holidaysMode() + dir + 3) % 3); break;
    case NIGHT: apply(("night=" + std::to_string((settings::nightMode() + dir + settings::NIGHT_MODES) % settings::NIGHT_MODES) + "\n").c_str()); break;
    case PAGES: page_sel = (page_sel + dir + pages::listedCount()) % pages::listedCount(); break;
    case HELP: help_page = (help_page + dir + HELP_COUNT) % HELP_COUNT; break;
    default: return;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
// The view (ui/screens/settings_screen draws it)
// ---------------------------------------------------------------------------------------------------------------------

static_assert(SettingsView::ROWS == ROWS, "settings list rows");

static void valueView(SettingsView &v)
{
  using NoteInk = SettingsView::NoteInk;
  v.panel = SettingsView::Panel::Value;
  v.what = T(ITEMS[sel].what_en);
  switch (sel) {
    case THEME: v.value = host().theme_name(); break;
    case CLOCK: v.value = settings::h24() ? T("24 HOUR") : T("12 HOUR"); break;
    case UNITS:
      v.value = settings::fahrenheit() ? "°F" : "°C";
      v.note = settings::fahrenheit() ? "FAHRENHEIT" : T("CELSIUS");
      break;
    case LANG: v.value = Lang().name; break;
    case BRIGHT: {
      int b = host().brightness();
      v.value = b < 0 ? std::string("-") : std::to_string(b) + "%";
      v.meter = b;
      break;
    }
    case CITY:
      v.value = city_idx >= 0 ? app::city::at(city_idx).name : settings::city().c_str();
      if (app::city::look() == Look::Running) v.note = T("LOOKING UP..."), v.note_ink = NoteInk::Hot;
      else if (app::city::look() == Look::Found && nowMs() - app::city::doneMs() < NOTE_MS) v.note = T("FOUND BY YOUR IP");
      else if (app::city::look() == Look::Failed && nowMs() - app::city::doneMs() < NOTE_MS) v.note = T("NOT FOUND, TRY THE LIST");
      else v.note = T("TAP THE NAME: FIND ME BY IP");
      break;
    case CYCLE: {
      int m = cycleMin();
      v.value = m ? std::to_string(m) + T(" MIN") : std::string(T("OFF"));
      break;
    }
    case PAGES: {
      page_sel = std::clamp(page_sel, 0, pages::listedCount() - 1);
      v.value = pages::listedName(page_sel);
      bool shown = pages::listedShown(page_sel);
      v.note = !pages::listedCanHide(page_sel) ? T("ALWAYS SHOWN") : shown ? T("SHOWN") : T("HIDDEN");
      v.note_ink = shown ? NoteInk::Lit : NoteInk::Hot;
      break;
    }
    case HOLIDAYS: {
      static const char *const EN[] = { N_("BY DATE"), N_("ALWAYS"), N_("OFF") };
      v.value = T(EN[app::ui_prefs::holidaysMode()]);
      if (app::ui_prefs::holidaysMode() == 0) v.note = T("DEC 1 - JAN 6");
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

void view(SettingsView &v)
{
  v.count = ITEM_COUNT;
  v.sel = sel;
  v.top = listTop(sel, ITEM_COUNT);
  for (int r = 0; r < SettingsView::ROWS; r++) v.rows[r] = T(ITEMS[v.top + r].en);
  if (sel == HELP) {
    const HelpPage &h = HELP_PAGES[help_page];
    v.panel = SettingsView::Panel::Lines;
    v.title = T(h.title);
    v.corner = std::to_string(help_page + 1) + "/" + std::to_string(HELP_COUNT);
    for (int i = 0; i < 4; i++) v.lines[i] = T(h.en[i]);
  } else if (sel == WIFI) {
    bool up = host().net_up();
    v.panel = SettingsView::Panel::Lines;
    v.title = up ? T("SCAN FOR SETTINGS") : T("NETWORK");
    v.lines[0] = up ? host().wifi_ssid() : std::string(T("NOT CONNECTED"));
    v.lines[1] = up ? host().ip() : std::string();
    v.lines[2] = up ? T("SIGNAL ") + std::to_string(host().rssi()) + " DBM" : std::string();
    v.lines[3] = T("HOLD: NEW WI-FI");
    v.first_lit = true;
    if (up) v.qr = "http://" + v.lines[1] + "/settings";  // the IP: Android often cannot resolve .local
  } else if (sel == ABOUT) {
    v.panel = SettingsView::Panel::Lines;
    v.title = T("ABOUT");
    v.first_lit = true;
    std::string site = host().device_name() + ".local/settings";
    v.lines[0] = "PHOSPHOR " FW_VERSION;
    if (!host().update_newer().empty()) {  // a newer release is out: say so, with where to get it (the device never installs it)
      v.lines[1] = std::string(T("NEW: ")) + host().update_newer();
      v.lines[2] = host().update_site();
      v.lines[3] = site;
    } else {
      v.lines[1] = T("MORE ON YOUR PHONE:");
      v.lines[2] = site;
      v.lines[3] = "github.com/melihkoray/phosphor";
    }
  } else {
    valueView(v);
  }
}

const char *alert() { return sel == WIFI && wifiConfirming() ? T("HOLD AGAIN: FORGET WI-FI + SETUP") : nullptr; }

// ---------------------------------------------------------------------------------------------------------------------
// Touch
// ---------------------------------------------------------------------------------------------------------------------

void step(int dir)
{
  sel = std::clamp(sel + dir, 0, ITEM_COUNT - 1);
}

// Same path as holding BOOT for 5 s: notice, then forget the network and open the setup portal.
void hold()
{
  if (sel != WIFI) return;
  if (!wifiConfirming()) {
    wifi_confirm_until = nowMs() + 5000;
    return;
  }
  wifi_confirm_until = 0;
  host().reset_wifi();
}

void select(int item, int page)
{
  sel = std::clamp(item, 0, ITEM_COUNT - 1);
  help_page = std::clamp(page, 0, HELP_COUNT - 1);
}

void tap(int x, int y)
{
  Layout l;
  host().settings_layout(l.list_right, l.row_y, l.row_h, l.panel_mid, l.zone_l, l.zone_r);
  TapResult r = tap(l, sel, ITEM_COUNT, x, y, sel == HELP, sel == WIFI || sel == ABOUT);
  switch (r.what) {
    case Tap::Row: sel = r.item; break;
    case Tap::Back: change(-1); break;
    case Tap::Next: change(1); break;
    case Tap::Value:
      if (sel == CITY) startLookup();
      else if (sel == PAGES) pages::setListedShown(page_sel, !pages::listedShown(page_sel));
      else change(1);
      break;
    case Tap::None: break;
  }
}

}  // namespace model::settings_menu
