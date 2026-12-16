#pragma once

// Power log: what the board did with its power, kept in NVS so it survives a crash, a watchdog reset and a battery that
// ran flat. One record per event that matters (boot and its reset reason, night sleep in and out with how long and what
// woke it, why sleep was refused, charging seen or gone, the night window starting and ending, low battery and the cut
// off). The light-sleep steps of a night are not logged one by one: their count rides on the record that ends the sleep.
//
// Storage: POWERLOG_SLOTS records in NVS namespace "plog", one blob per slot ("r00".."r39"), slot = seq % slots. A
// record is written with one nvs_set_blob + commit, which NVS makes atomic (the old entry stays valid until the new one
// is complete), so a power cut loses at most the record being written and never the others. No head pointer: the order
// comes from the sequence number in each record. A record is a few NVS entries; at a few dozen events a day the 20 KB
// NVS partition sees about one page erase a day, far inside the flash's endurance.
//
// The ring logic below has no ESP dependency so the host test (firmware/test/power_log_host_test.cpp) checks it.

#include <cstdint>
#include <cstring>
#include <string>

// Append only: stored values.
enum class PowerEvent : uint8_t {
  Boot = 1,       // arg = esp_reset_reason_t
  SleepEnter,     // light sleep begins
  SleepExit,      // arg = WakeCause, b = SleepBlock that ended it (WakeCause::Policy), a = seconds asleep,
                  // c = timer steps, d = stray wake-ups (an expander edge that was no touch)
  Blocked,        // arg = SleepBlock: idle at night, but sleep refused (logged when the reason changes)
  ChargeOn,       // the battery reads as charging
  ChargeOff,
  NightStart,
  NightEnd,
  BatteryLow,     // a = the cut-off threshold in mV; the voltage stays under it, the cut-off is being confirmed
  CutOff,         // a = threshold mV: the battery latch is released now
  CutOffSkipped,  // arg = 1: still running after the release, so on external power; arg = 2: USB host present
  DstShift,       // a = new UTC offset in minutes + 1440 (the RTC moved to the new local time), c = old one, same
  SleepFailed,    // arg = stage (1 wake-up sources, 2 light-sleep entry, 3 the step's timer), b = failures in a row,
                  // a = the esp_err_t (low 16 bits), c = failures in this night sleep; d = 1: the sleep gave up
  CutOffHeld,     // a = threshold mV: PWR still held when the external-power check timed out; the latch stays open,
                  // so on battery the board goes off when PWR is let go (the PWR circuit bypasses the latch)
};

// Battery: a cut-off is waiting for PWR to be let go; SleepError: light sleep could not be entered (see SleepFailed).
enum class WakeCause : uint8_t { None = 0, Touch, PwrKey, BootKey, Policy, Battery, SleepError };

#define POWERLOG_SLOTS 40

#pragma pack(push, 1)
struct PowerRecord {
  uint32_t seq;   // 1, 2, 3, ...; 0 = empty slot
  uint32_t t;     // local time, seconds since 2000-01-01 00:00 (RTC); 0 = clock not set
  uint8_t ev;     // PowerEvent
  uint8_t arg;
  uint8_t b;
  uint8_t pct;    // battery percent, 255 = unknown
  uint16_t mv;    // battery mV, 0 = unknown
  uint16_t a, c, d;
};
#pragma pack(pop)
static_assert(sizeof(PowerRecord) == 20, "stored format");

// Seconds since 2000-01-01 00:00 of a calendar time, no time zone involved (the RTC keeps local time).
inline uint32_t powerLogTime(int y, int mo, int d, int h, int mi, int s)
{
  if (y < 2000 || mo < 1 || mo > 12 || d < 1 || d > 31) return 0;
  y -= mo <= 2;  // days from civil (H. Hinnant), shifted to 2000-01-01
  int era = y / 400, yoe = y - era * 400;
  int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  int64_t days = (int64_t)era * 146097 + doe - 730425;  // 730425 = days from 0000-03-01 to 2000-01-01
  return (uint32_t)(days * 86400 + h * 3600 + mi * 60 + s);  // 64-bit: long is 32 bits on the ESP32
}

// The reverse, for reading the log back.
inline void powerLogCivil(uint32_t t, int &y, int &mo, int &d, int &h, int &mi, int &s)
{
  int64_t z = (int64_t)(t / 86400) + 730425, era = z / 146097, doe = z - era * 146097;
  int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  d = (int)(doy - (153 * mp + 2) / 5 + 1);
  mo = (int)(mp < 10 ? mp + 3 : mp - 9);
  y = (int)(yoe + era * 400 + (mo <= 2));
  h = (int)(t % 86400 / 3600);
  mi = (int)(t % 3600 / 60);
  s = (int)(t % 60);
}

// The ring over any storage with bool read(int slot, PowerRecord &) / bool write(int slot, const PowerRecord &).
template <class Store, int SLOTS = POWERLOG_SLOTS>
class PowerRing {
 public:
  explicit PowerRing(Store &s) : store_(s) {}

  // Finds the newest record; slots that are missing or unreadable count as empty.
  void begin()
  {
    last_ = 0;
    for (int i = 0; i < SLOTS; i++) {
      PowerRecord r;
      if (store_.read(i, r) && r.seq && r.seq % SLOTS == (uint32_t)i && r.seq > last_) last_ = r.seq;
    }
  }

  bool add(PowerRecord r)
  {
    r.seq = last_ + 1;
    if (!store_.write((int)(r.seq % SLOTS), r)) return false;
    last_ = r.seq;
    return true;
  }

  // Up to max records, newest first; returns how many. Records of an older lap left in a slot are skipped.
  int newest(PowerRecord *out, int max)
  {
    int n = 0;
    for (uint32_t seq = last_; seq > 0 && last_ - seq < (uint32_t)SLOTS && n < max; seq--) {
      PowerRecord r;
      if (store_.read((int)(seq % SLOTS), r) && r.seq == seq) out[n++] = r;
    }
    return n;
  }

  uint32_t last() const { return last_; }

 private:
  Store &store_;
  uint32_t last_ = 0;
};

// Board side (PowerLog.cpp, NVS).
struct DateTime;
void PowerLog_Begin();  // reads the ring; call once NVS is up
void PowerLog_Add(PowerEvent ev, const DateTime &now, uint16_t mv, uint8_t pct, uint8_t arg = 0, uint16_t a = 0,
                  uint16_t c = 0, uint16_t d = 0, uint8_t b = 0);
// JSON array of the newest records, newest first, for /status.
std::string PowerLog_Json(int max);
