#pragma once

// User settings of the desk gadget, kept in a small text file on the board's flash (LittleFS on the "ffat"
// partition) and edited from a phone at http://<name>.local/settings. Nothing here needs a rebuild: city, language,
// clock style, pomodoro lengths and the whole radio list.
//
// File format, one setting per line (the same text is what GET /api/settings returns and POST /api/settings takes):
//   city=Lisbon
//   lat=38.7167
//   lon=-9.1333
//   lang=tr                 en | tr | pl (the codes in the language files, Lang.cpp); an unknown code is English
//   h24=1                   24-hour clock
//   unit=c                  c | f, temperatures (and wind in mph with f)
//   focus=25  short=5  long=15   pomodoro minutes
//   night=2                 night window: 0 off, 1 22:00-07:00, 2 23:00-07:00, 3 00:00-08:00, 4 night_from-night_to
//   night_from=22:30  night_to=06:45   the custom window (night=4)
//   night_dim=15            screen percent in the night window
//   sleep=1                 night sleep (screen dark, Wi-Fi off): 0 never, 1 on battery, 2 also on USB
//   sleep_after=60          seconds without a touch or a button before it
//   lowbatt=20  lowbatt_dim=20   ask to dim below this battery percent (0 = never), to this screen percent
//   hide=radio,snow         pages left out of the swipe ring (clock and settings cannot be hidden)
//   group=80S|80s           radio button label (up to 6 letters) | full genre name; order = button order
//   station=0|Heart 80s|http://...   group index | name | stream URL (MP3 or AAC over HTTP/HTTPS)

#include <stdint.h>
#include <string>
#include "../lang/Lang.h"
#include <memory>

struct RadioGroup {
  std::string key;   // on the preset button
  std::string name;  // above the station name
};

struct RadioStation {
  uint8_t group;
  std::string name;
  std::string url;
};

namespace settings {

constexpr int MAX_GROUPS = 7;
constexpr int MAX_STATIONS = 60;

void begin();                                // mount the file system, load the file or the defaults
std::string text();                               // all settings in the file format
bool apply(const std::string &body, std::string &err); // parse, check, save, take effect
void applyOrWarn(const std::string &body);  // apply, an error only logged (the on-device pages' own lines)
uint32_t version();                          // goes up on every apply (weather refetches, radio reloads)

// All settings, as the file holds them. Other tasks than the main loop read them only through snapshot().
struct Data {
  std::string city = "Istanbul";
  float lat = 41.01f, lon = 28.98f;
  lang::Id language = lang::Id::EN;
  bool h24 = true;
  bool fahr = false;
  int focus = 25, short_b = 5, long_b = 15;
  int night = 0;  // night dim window, index into NIGHTS (0 = off)
  int night_from = 22 * 60, night_to = 7 * 60;  // the custom window (night = 4), minutes of the day
  int night_dim = 15;
  int sleep = 1, sleep_after = 60;
  int lowbatt = 20, lowbatt_dim = 20;
  std::string hide;    // comma list of hidden page keys
  std::string tz;      // POSIX TZ that replaces the automatic zone; empty = automatic
  RadioGroup groups[MAX_GROUPS];
  int n_groups = 0;
  RadioStation stations[MAX_STATIONS];
  int n_stations = 0;
};

// An immutable copy of the settings for other tasks (the weather task): taken under a mutex, used outside it, valid for
// as long as the caller holds it. A task that sees version() change and then takes snapshot() gets that version or a
// newer one. The accessors below read the live copy and are for the main loop and HTTP handlers only.
std::shared_ptr<const Data> snapshot();

lang::Id language();  // of the texts on screen
bool h24();
bool fahrenheit();
// Night dim: 0 = off, 1 = 22:00-07:00, 2 = 23:00-07:00, 3 = 00:00-08:00, 4 = night_from-night_to. The screen goes
// down to nightDimPct().
constexpr int NIGHT_MODES = 5;
int nightMode();
bool nightWindow(int mode, int &start_min, int &end_min);  // false for "off" (and an empty custom window)
int nightDimPct();
// Night sleep: 0 never, 1 on battery only, 2 on USB too; after sleepAfterS() seconds without a touch or a button.
int sleepMode();
int sleepAfterS();
// The low-battery question: below lowBattPct() (0 = never ask), dims to lowBattDimPct().
int lowBattPct();
int lowBattDimPct();
std::string city();
// Pages hidden from the ring, by page key ("radio", "snow", ...), as the comma list of the file.
bool pageHidden(const char *key);
std::string hiddenPages();
float lat();
float lon();
int focusMin();
int shortMin();
int longMin();

int groupCount();
const RadioGroup &group(int i);
int stationCount();
const RadioStation &station(int i);

// Zone name (IANA, e.g. "Europe/Warsaw") and UTC offset reported by the weather service for the chosen city; they set the
// clock's time zone, with daylight saving rules for the zones TimeZone.h knows. The tz= setting overrides them.
void setZone(const char *iana, int seconds);
void tick();  // main loop: applies a new time zone

}  // namespace settings

// The /settings page (SettingsPage.cpp).
extern const char SETTINGS_PAGE[];
