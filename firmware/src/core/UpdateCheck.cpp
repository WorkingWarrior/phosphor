#include "Snapshot.h"
#include "PortLocks.h"
#include <time.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>
#include <stdio.h>
#include <esp_log.h>
#include <esp_heap_caps.h>
#include "UpdateCheck.h"
#include "HttpGet.h"
#include "net.h"

#define MANIFEST_URL "https://melihkoray.github.io/phosphor/manifest.json"
#define SITE "melihkoray.github.io/phosphor"
#define FIRST_DELAY_MS 20000UL        // after boot: give Wi-Fi, NTP and the first radio start time to settle
#define POLL_MS 5000UL                // waiting for Wi-Fi / time
#define BUSY_RETRY_MS 60000UL         // radio playing: look again in a minute
#define FAIL_RETRY_MS (60UL * 60000)  // a failed request: again in an hour
#define INTERVAL_MS (24UL * 3600000)  // a good one: again in 24 h
#define MIN_FREE_HEAP 38000           // a TLS handshake wants most of the internal RAM that is left (about 47 KB idle); below it, wait

static bool (*busy_fn)() = nullptr;
// What the last check found (F-06): written by the check task as one snapshot, read as a copy by the UI and HTTP.
struct UpdateInfo {
  char newer[24];
  int code;  // HTTP status (or the negative esp_err_t) of the last request, for /status
  uint32_t heap_before, heap_after;
};
static UpdateInfo info_w{};  // check task only
static MuxSnapshot<UpdateInfo, PortMuxLock> info;

// "v1.2.0" or "1.2.0" -> major*1e6 + minor*1e3 + patch; -1 for anything else (a commit hash, "dev", "v1.0.2-3-g1a2b3c4").
static long parseVersion(const char *s)
{
  if (*s == 'v') s++;
  int part[3] = { 0, 0, 0 };
  for (int i = 0; i < 3; i++) {
    if (*s < '0' || *s > '9') return -1;
    while (*s >= '0' && *s <= '9') part[i] = part[i] * 10 + (*s++ - '0');
    if (i < 2) {
      if (*s != '.') return -1;
      s++;
    }
  }
  if (*s) return -1;
  if (part[0] > 999 || part[1] > 999 || part[2] > 999) return -1;
  return part[0] * 1000000L + part[1] * 1000L + part[2];
}

// The value of "version" in the small JSON body; false if it is not there.
static bool versionField(const std::string &body, char *out, size_t cap)
{
  const size_t npos = std::string::npos;
  size_t k = body.find("\"version\"");
  if (k == npos) return false;
  k = body.find(':', k);
  size_t a = k == npos ? npos : body.find('"', k);
  size_t b = a == npos ? npos : body.find('"', a + 1);
  if (b == npos || b - a - 1 >= cap) return false;
  strncpy(out, body.c_str() + a + 1, b - a - 1);
  out[b - a - 1] = 0;
  return true;
}

// One request. Returns true when the manifest was read (whatever it said).
static bool check()
{
  info_w.heap_before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  bool ok = false;
  char remote[24] = "";
  {
    std::string body;
    int code = Http_Get(MANIFEST_URL, body, 8000, 4096);  // the file is under 1 KB
    info_w.code = code;
    if (code == 200) {
      ok = versionField(body, remote, sizeof(remote));
    } else {
      ESP_LOGW("update", "HTTP %d", code);
    }
  }  // the TLS session is freed inside Http_Get
  info_w.heap_after = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  ESP_LOGI("update", "free heap %u -> %u B, remote %s", (unsigned)info_w.heap_before, (unsigned)info_w.heap_after,
           ok ? remote : "(none)");
  if (!ok) {
    info.publish(info_w);
    return false;
  }

  long mine = parseVersion(FW_VERSION), theirs = parseVersion(remote);
#ifdef UPDATE_TEST_VERSION  // bench builds only: pretend the site announced this release
  mine = parseVersion("v1.0.0");
  theirs = parseVersion(UPDATE_TEST_VERSION);
  strncpy(remote, UPDATE_TEST_VERSION, sizeof(remote) - 1);
#endif
  if (mine >= 0 && theirs > mine) {
    snprintf(info_w.newer, sizeof(info_w.newer), "v%ld.%ld.%ld", theirs / 1000000L, theirs / 1000 % 1000, theirs % 1000);
    ESP_LOGI("update", "%s is available (this is %s)", info_w.newer, FW_VERSION);
  } else {
    info_w.newer[0] = 0;
  }
  info.publish(info_w);  // the pages that show it redraw at least once a second
  return true;
}

static void updateTask(void *)
{
  vTaskDelay(pdMS_TO_TICKS(FIRST_DELAY_MS));
  for (;;) {
    time_t secs = time(nullptr);
    struct tm t;
    localtime_r(&secs, &t);
    bool ready = Net_Connected() && t.tm_year >= 124;
    if (!ready) {
      vTaskDelay(pdMS_TO_TICKS(POLL_MS));
      continue;
    }
    if ((busy_fn && busy_fn()) || heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < MIN_FREE_HEAP) {
      vTaskDelay(pdMS_TO_TICKS(BUSY_RETRY_MS));
      continue;
    }
    vTaskDelay(pdMS_TO_TICKS(check() ? INTERVAL_MS : FAIL_RETRY_MS));
  }
}

void UpdateCheck_Begin(bool (*busy)())
{
  busy_fn = busy;
  xTaskCreatePinnedToCore(updateTask, "update_check", 10240, nullptr, 1, nullptr, 0);
}

std::string UpdateCheck_Newer() { return info.read().newer; }
const char *UpdateCheck_Site() { return SITE; }
int UpdateCheck_Code() { return info.read().code; }
void UpdateCheck_Heap(uint32_t &before, uint32_t &after)
{
  UpdateInfo i = info.read();
  before = i.heap_before;
  after = i.heap_after;
}
