#ifdef BOARD_TOUCH349

#include "Settings.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "../../../core/Str.h"
#include <esp_log.h>
#include <algorithm>
#include <memory>
#include "../../../core/Prefs.h"
#include <esp_littlefs.h>
#include <esp_partition.h>
#include <stdio.h>
#include <sys/stat.h>
#include "Stations.h"
#include "../../../core/net.h"
#include "../../../core/TimeZone.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <time.h>

namespace settings {

// LittleFS on the "ffat" partition, mounted at /fs.
static const char *PATH = "/fs/settings.txt";
static const char *TMP_PATH = "/fs/settings.tmp";

struct Values {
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

// About 3.5 KB (60 stations of std::string): every other Values lives on the heap, not on a task's stack.
static Values cur;
static bool fs_ok = false;
static uint32_t ver = 1;
// The zone the weather service reported (its fetch runs in another task) and the TZ string set from it last.
static char pending_name[48] = "";
static int pending_off = 0x7fffffff;
static time_t pending_at = 0;  // when that offset was read (UTC); 0 = the clock was not set then
static portMUX_TYPE zone_mux = portMUX_INITIALIZER_UNLOCKED;
static bool zone_dirty = false;  // a new zone, new settings: work the TZ string out again
static std::string applied_tz;

static void defaults(Values &v)
{
  v = std::move(*std::make_unique<Values>());
  v.n_groups = DEFAULT_GROUP_COUNT;
  for (int i = 0; i < v.n_groups; i++) v.groups[i] = { DEFAULT_GROUPS[i].key, DEFAULT_GROUPS[i].name };
  v.n_stations = std::min(DEFAULT_STATION_COUNT, MAX_STATIONS);
  for (int i = 0; i < v.n_stations; i++)
    v.stations[i] = { DEFAULT_STATIONS[i].genre, DEFAULT_STATIONS[i].name, DEFAULT_STATIONS[i].url };
}

static std::string clean(std::string s, int max_len)
{
  str::replaceAll(s, "\r", "");
  str::replaceAll(s, "\n", " ");
  str::replaceAll(s, "|", "/");
  str::trim(s);
  if ((int)s.length() > max_len) s = str::sub(s, 0, max_len);
  return s;
}

static std::string hhmm(int min)
{
  char t[24];
  snprintf(t, sizeof(t), "%02d:%02d", min / 60, min % 60);
  return t;
}

// "HH:MM" into minutes of the day; -1 when it is not a time.
static int minutesOf(std::string s)
{
  str::trim(s);
  size_t colon = s.find(':');
  if (colon == std::string::npos || colon < 1) return -1;
  int h = atol(str::sub(s, 0, colon).c_str()), m = atol(str::sub(s, colon + 1).c_str());
  if (h < 0 || h > 23 || m < 0 || m > 59) return -1;
  return h * 60 + m;
}

static std::string serialize(const Values &v)
{
  std::string out;
  out.reserve(256 + v.n_stations * 96);
  out += "city=" + v.city + "\n";
  out += "lat=" + str::fmt("%.4f", v.lat) + "\n";
  out += "lon=" + str::fmt("%.4f", v.lon) + "\n";
  out += std::string("lang=") + lang::data(v.language).code + "\n";
  out += std::string("h24=") + (v.h24 ? "1" : "0") + "\n";
  out += std::string("unit=") + (v.fahr ? "f" : "c") + "\n";
  out += "night=" + std::to_string(v.night) + "\n";
  out += "night_from=" + hhmm(v.night_from) + "\n";
  out += "night_to=" + hhmm(v.night_to) + "\n";
  out += "night_dim=" + std::to_string(v.night_dim) + "\n";
  out += "sleep=" + std::to_string(v.sleep) + "\n";
  out += "sleep_after=" + std::to_string(v.sleep_after) + "\n";
  out += "lowbatt=" + std::to_string(v.lowbatt) + "\n";
  out += "lowbatt_dim=" + std::to_string(v.lowbatt_dim) + "\n";
  out += "hide=" + v.hide + "\n";
  out += "tz=" + v.tz + "\n";
  out += "focus=" + std::to_string(v.focus) + "\n";
  out += "short=" + std::to_string(v.short_b) + "\n";
  out += "long=" + std::to_string(v.long_b) + "\n";
  for (int i = 0; i < v.n_groups; i++) out += "group=" + v.groups[i].key + "|" + v.groups[i].name + "\n";
  for (int i = 0; i < v.n_stations; i++)
    out += "station=" + std::to_string(v.stations[i].group) + "|" + v.stations[i].name + "|" + v.stations[i].url + "\n";
  return out;
}

// Parses the file format into v. Unknown keys are skipped; groups and stations replace the lists when present.
static bool parse(const std::string &body, Values &v, std::string &err)
{
  bool any_group = false, any_station = false;
  size_t start = 0;
  while (start < body.size()) {
    size_t end = body.find('\n', start);
    if (end == std::string::npos) end = body.size();
    std::string line = str::sub(body, start, end);
    start = end + 1;
    str::replaceAll(line, "\r", "");
    size_t eq = line.find('=');
    if (eq == std::string::npos || eq == 0) continue;
    std::string k = str::sub(line, 0, eq), val = str::sub(line, eq + 1);
    str::trim(k);
    if (k == "city") v.city = clean(val, 48);
    else if (k == "lat") v.lat = (float)atof(val.c_str());
    else if (k == "lon") v.lon = (float)atof(val.c_str());
    else if (k == "lang" && !lang::fromCode(val.c_str(), v.language)) v.language = lang::Id::EN;  // unknown: English, as before
    else if (k == "h24") v.h24 = atol(val.c_str()) != 0;
    else if (k == "unit") v.fahr = val.starts_with("f");
    else if (k == "night") v.night = std::clamp<long>(atol(val.c_str()), 0, NIGHT_MODES - 1);
    else if (k == "night_from" || k == "night_to") {
      int m = minutesOf(val);
      if (m < 0) { err = k + " must be a time like 22:30"; return false; }
      (k == "night_from" ? v.night_from : v.night_to) = m;
    }
    else if (k == "night_dim") v.night_dim = atol(val.c_str());
    else if (k == "sleep") v.sleep = atol(val.c_str());
    else if (k == "sleep_after") v.sleep_after = atol(val.c_str());
    else if (k == "lowbatt") v.lowbatt = atol(val.c_str());
    else if (k == "lowbatt_dim") v.lowbatt_dim = atol(val.c_str());
    else if (k == "hide") {
      str::trim(val);
      str::lower(val);
      v.hide = clean(val, 120);
    }
    else if (k == "tz") {
      str::trim(val);
      if (val.length() > 47) { err = "tz is at most 47 characters"; return false; }
      for (char c : val)
        if (c < 0x21 || c > 0x7e) { err = "tz must be printable ASCII without spaces"; return false; }
      // A POSIX TZ string always carries the standard offset (a digit); a zone name like Europe/Warsaw does not, and the
      // C library here has no zone database, so it would silently run on UTC.
      if (!val.empty() && val.find_first_of("0123456789") == std::string::npos) {
        err = "tz must be a POSIX TZ string such as CET-1CEST,M3.5.0,M10.5.0/3";
        return false;
      }
      v.tz = val;
    }
    else if (k == "focus") v.focus = atol(val.c_str());
    else if (k == "short") v.short_b = atol(val.c_str());
    else if (k == "long") v.long_b = atol(val.c_str());
    else if (k == "group") {
      if (!any_group) v.n_groups = 0, any_group = true;
      if (v.n_groups >= MAX_GROUPS) { err = "at most 7 radio groups"; return false; }
      size_t bar = val.find('|');
      std::string key = clean(bar == std::string::npos ? val : str::sub(val, 0, bar), 6), name = clean(bar == std::string::npos ? val : str::sub(val, bar + 1), 16);
      if (!key.length()) { err = "a radio group has no label"; return false; }
      v.groups[v.n_groups++] = { key, name.length() ? name : key };
    } else if (k == "station") {
      if (!any_station) v.n_stations = 0, any_station = true;
      if (v.n_stations >= MAX_STATIONS) { err = "at most 60 stations"; return false; }
      size_t b1 = val.find('|'), b2 = b1 == std::string::npos ? std::string::npos : val.find('|', b1 + 1);
      if (b2 == std::string::npos) { err = "station line needs group|name|url"; return false; }
      int g = atol(str::sub(val, 0, b1).c_str());
      std::string name = clean(str::sub(val, b1 + 1, b2), 16), url = clean(str::sub(val, b2 + 1), 240);
      if (!url.starts_with("http://") && !url.starts_with("https://")) { err = "station URL must start with http"; return false; }
      v.stations[v.n_stations++] = { (uint8_t)std::max(g, 0), name.length() ? name : std::string("STATION"), url };
    }
  }
  if (v.lat < -90 || v.lat > 90 || v.lon < -180 || v.lon > 180) { err = "latitude/longitude out of range"; return false; }
  v.focus = std::clamp(v.focus, 1, 180);
  v.short_b = std::clamp(v.short_b, 1, 60);
  v.long_b = std::clamp(v.long_b, 1, 120);
  v.night_dim = std::clamp(v.night_dim, 1, 100);
  v.sleep = std::clamp(v.sleep, 0, 2);
  v.sleep_after = std::clamp(v.sleep_after, 15, 3600);
  v.lowbatt = std::clamp(v.lowbatt, 0, 50);
  v.lowbatt_dim = std::clamp(v.lowbatt_dim, 1, 100);
  if (v.n_groups < 1) { err = "need at least one radio group"; return false; }
  if (v.n_stations < 1) { err = "need at least one station"; return false; }
  for (int i = 0; i < v.n_stations; i++)
    if (v.stations[i].group >= v.n_groups) { err = "station '" + v.stations[i].name + "' points at a missing group"; return false; }
  return true;
}

static bool save(const Values &v)
{
  if (!fs_ok) return false;
  FILE *f = fopen(TMP_PATH, "w");
  if (!f) return false;
  std::string s = serialize(v);
  bool ok = fwrite(s.c_str(), 1, s.length(), f) == s.length();
  ok = fclose(f) == 0 && ok;
  if (!ok) return false;
  return ::rename(TMP_PATH, PATH) == 0;  // LittleFS replaces the old file in one commit
}

// v1.1 moved "ffat" (partitions.csv). The first boot on the new table reads settings.txt from where the old 9.9 MB
// LittleFS was (0x610000), read-only, before anything writes there; the installer leaves most of that flash as it was.
// Done once (NVS flag); a file the old table never had, or one the installer overwrote, just leaves the defaults.
static std::string rescueOldSettings()
{
  static const uint32_t OLD_ADDR = 0x610000, OLD_SIZE = 0x9E0000;
  const esp_partition_t *now = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "ffat");
  if (!now || now->address == OLD_ADDR) return "";  // still the old table: nothing moved yet
  Prefs p;
  p.begin("fsmove", false);
  bool done = p.getBool("done", false);
  p.putBool("done", true);
  p.end();
  if (done) return "";

  esp_partition_t old = {};
  old.flash_chip = now->flash_chip;
  old.type = ESP_PARTITION_TYPE_DATA;
  old.subtype = ESP_PARTITION_SUBTYPE_DATA_FAT;
  old.address = OLD_ADDR;
  old.size = OLD_SIZE;
  old.erase_size = now->erase_size;
  strcpy(old.label, "ffat_old");
  old.readonly = true;

  esp_vfs_littlefs_conf_t conf = {};
  conf.base_path = "/old";
  conf.partition = &old;
  conf.format_if_mount_failed = false;
  conf.read_only = true;
  std::string body;
  if (esp_vfs_littlefs_register(&conf) == ESP_OK) {
    FILE *f = fopen("/old/settings.txt", "r");
    if (f) {
      char buf[256];
      size_t n;
      while ((n = fread(buf, 1, sizeof(buf), f)) > 0) body.append(buf, n);
      fclose(f);
    }
    esp_vfs_littlefs_unregister_partition(&old);
  }
  ESP_LOGI("settings", "old file system %s", body.length() ? "found, carried over" : "not readable");
  return body;
}

void begin()
{
  defaults(cur);
  std::string rescued = rescueOldSettings();  // before the new "ffat" is mounted (and maybe formatted)
  esp_vfs_littlefs_conf_t conf = {};
  conf.base_path = "/fs";
  conf.partition_label = "ffat";
  conf.grow_on_mount = true;
  esp_err_t e = esp_vfs_littlefs_register(&conf);
  if (e == ESP_FAIL && esp_littlefs_format("ffat") == ESP_OK) e = esp_vfs_littlefs_register(&conf);  // unreadable: start empty
  fs_ok = e == ESP_OK;
  struct stat st;
  if (fs_ok && rescued.length() && stat(PATH, &st) != 0) {
    FILE *f = fopen(PATH, "w");
    if (f) {
      fwrite(rescued.c_str(), 1, rescued.length(), f);
      fclose(f);
    }
  }
  if (!fs_ok) {
    ESP_LOGW("settings", "no file system, using defaults");
    return;
  }
  FILE *f = fopen(PATH, "r");
  if (!f) return;
  std::string body;
  char buf[256];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) body.append(buf, n);
  fclose(f);
  auto v = std::make_unique<Values>();
  defaults(*v);
  std::string err;
  if (parse(body, *v, err)) cur = std::move(*v);
  else ESP_LOGW("settings", "bad file (%s), using defaults", err.c_str());
}

std::string text() { return serialize(cur); }

bool apply(const std::string &body, std::string &err)
{
  auto v = std::make_unique<Values>(cur);
  if (!parse(body, *v, err)) return false;
  cur = std::move(*v);
  if (!save(cur)) {
    err = "could not write the settings file";
    return false;
  }
  zone_dirty = true;  // new city or a new tz override: work the TZ string out again
  ver++;
  return true;
}

uint32_t version() { return ver; }
lang::Id language() { return cur.language; }
bool h24() { return cur.h24; }
bool fahrenheit() { return cur.fahr; }
int nightMode() { return cur.night; }
// Window of each night mode as start and end minute of the day (it wraps past midnight when start > end).
bool nightWindow(int mode, int &start_min, int &end_min)
{
  static const int W[4][2] = { { 0, 0 }, { 22 * 60, 7 * 60 }, { 23 * 60, 7 * 60 }, { 0, 8 * 60 } };
  mode = std::clamp(mode, 0, NIGHT_MODES - 1);
  if (mode == 4) {
    start_min = cur.night_from;
    end_min = cur.night_to;
    return start_min != end_min;
  }
  start_min = W[mode][0];
  end_min = W[mode][1];
  return mode > 0;
}
int nightDimPct() { return cur.night_dim; }
int sleepMode() { return cur.sleep; }
int sleepAfterS() { return cur.sleep_after; }
int lowBattPct() { return cur.lowbatt; }
int lowBattDimPct() { return cur.lowbatt_dim; }
std::string city() { return cur.city; }
std::string hiddenPages() { return cur.hide; }
bool pageHidden(const char *key)
{
  size_t n = strlen(key), i = 0;
  while (i < cur.hide.size()) {  // whole words of the comma list
    size_t j = cur.hide.find(',', i);
    if (j == std::string::npos) j = cur.hide.size();
    if (j - i == n && !strncmp(cur.hide.c_str() + i, key, n)) return true;
    i = j + 1;
  }
  return false;
}
float lat() { return cur.lat; }
float lon() { return cur.lon; }
int focusMin() { return cur.focus; }
int shortMin() { return cur.short_b; }
int longMin() { return cur.long_b; }
int groupCount() { return cur.n_groups; }
const RadioGroup &group(int i) { return cur.groups[std::clamp(i, 0, cur.n_groups - 1)]; }
int stationCount() { return cur.n_stations; }
const RadioStation &station(int i) { return cur.stations[std::clamp(i, 0, cur.n_stations - 1)]; }

void setZone(const char *iana, int seconds)
{
  portENTER_CRITICAL(&zone_mux);
  strlcpy(pending_name, iana ? iana : "", sizeof(pending_name));
  pending_off = seconds;
  pending_at = time(nullptr);
  zone_dirty = true;
  portEXIT_CRITICAL(&zone_mux);
}

static void applyTz(const std::string &tz)
{
  if (tz == applied_tz) return;
  applied_tz = tz;
  Net_SetTimezone(tz.c_str());
}

void tick()
{
  if (!cur.tz.empty()) {  // the override wins over whatever the weather says
    applyTz(cur.tz);
    return;
  }
  const time_t VALID = 1704067200;  // 2024-01-01: before it the system clock is not set (no NTP answer yet)
  portENTER_CRITICAL(&zone_mux);
  bool dirty = zone_dirty;
  char name[sizeof(pending_name)];
  strlcpy(name, pending_name, sizeof(name));
  int off = pending_off;
  time_t at = pending_at;
  portEXIT_CRITICAL(&zone_mux);
  if (!dirty || off == 0x7fffffff) return;
  // The offset is read against the instant it was reported at, not the time now: hours later daylight saving may have
  // changed and the old offset would read as the other half of the rule (a standard offset an hour off). Reported before
  // the clock was set: the time now is the best guess, once there is one.
  if (at < VALID) at = time(nullptr);
  if (at < VALID) return;  // daylight saving cannot be told yet, try again
  portENTER_CRITICAL(&zone_mux);
  zone_dirty = false;
  portEXIT_CRITICAL(&zone_mux);
  char tz[48];
  tz_posixFor(name, off, at, tz, sizeof(tz));
  applyTz(tz);
}

}  // namespace settings

// The language on screen for T() (Lang.h): the settings own it, so there is one copy of it and it is right from the first
// call on (the defaults until begin() has read the file).
lang::Id lang::current() { return settings::language(); }

#endif
