#include "PowerLog.h"
#include "DateTime.h"
#include <nvs.h>
#include <esp_log.h>
#include <cstdio>
#include <mutex>
#include "PortLocks.h"

// Slots are NVS blobs "r00".."r39" in namespace "plog". The handle stays open: opening NVS on every event would cost
// more than the write.
namespace {
struct NvsStore {
  nvs_handle_t h = 0;
  static void key(int slot, char *k) { snprintf(k, 4, "r%02d", slot); }
  bool read(int slot, PowerRecord &r)
  {
    char k[4];
    key(slot, k);
    size_t len = sizeof(r);
    return h && nvs_get_blob(h, k, &r, &len) == ESP_OK && len == sizeof(r);
  }
  bool write(int slot, const PowerRecord &r)
  {
    char k[4];
    key(slot, k);
    return h && nvs_set_blob(h, k, &r, sizeof(r)) == ESP_OK && nvs_commit(h) == ESP_OK;
  }
};
NvsStore store;
PowerRing<NvsStore> ring(store);
// The main loop writes, GET /power reads from the HTTP task beside it: the ring's sequence state and the record buffer
// below are used under this lock.
RtosMutex ring_lock;
}  // namespace

void PowerLog_Begin()
{
  if (store.h) return;
  if (nvs_open("plog", NVS_READWRITE, &store.h) != ESP_OK) {
    store.h = 0;
    ESP_LOGE("plog", "NVS namespace not opened: no power log");
    return;
  }
  ring.begin();
}

void PowerLog_Add(PowerEvent ev, const DateTime &now, uint16_t mv, uint8_t pct, uint8_t arg, uint16_t a, uint16_t c,
                  uint16_t d, uint8_t b)
{
  PowerRecord r = {};
  r.t = powerLogTime(now.year, now.month, now.day, now.hour, now.minute, now.second);
  r.ev = (uint8_t)ev;
  r.arg = arg;
  r.b = b;
  r.pct = pct;
  r.mv = mv;
  r.a = a;
  r.c = c;
  r.d = d;
  std::lock_guard<RtosMutex> hold(ring_lock);
  if (!ring.add(r)) ESP_LOGW("plog", "event %d not stored", (int)ev);
}

// [[seq, "YYYY-MM-DD hh:mm:ss", ev, arg, b, pct, mv, a, c, d], ...]: numbers as stored, decoded by PowerLog.h.
std::string PowerLog_Json(int max)
{
  std::lock_guard<RtosMutex> hold(ring_lock);
  static PowerRecord recs[POWERLOG_SLOTS];
  int n = ring.newest(recs, max < POWERLOG_SLOTS ? max : POWERLOG_SLOTS);
  std::string out = "[";
  for (int i = 0; i < n; i++) {
    const PowerRecord &r = recs[i];
    int y = 0, m = 0, d = 0, hh = 0, mi = 0, ss = 0;
    if (r.t) powerLogCivil(r.t, y, m, d, hh, mi, ss);
    char buf[112];
    snprintf(buf, sizeof(buf), "%s[%lu,\"%04d-%02d-%02d %02d:%02d:%02d\",%u,%u,%u,%u,%u,%u,%u,%u]", i ? "," : "",
             (unsigned long)r.seq, y, m, d, hh, mi, ss, r.ev, r.arg, r.b, r.pct, r.mv, r.a, r.c, r.d);
    out += buf;
  }
  return out + "]";
}
