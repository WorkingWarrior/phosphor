// Wi-Fi setup portal, mDNS name, NTP time and the HTTP API.
//
//   GET  /         control page (send text or an image from any browser)
//   GET  /status   JSON status
//   GET  /power    the power log, newest first (core/PowerLog.h): [[seq, local time, event, arg, b, pct, mV, a, c, d], ...]
//   GET  /screen   what is on screen now, local pages too, in the board's format (RGB565)
//   POST /text     text=..., title=..., ttl=seconds
//   POST /image    multipart file in the board's frame format (RGB565 640x172), ttl=seconds
//   POST /clock    back to the clock page
//   POST /page     name=clock|radio|weather|timer|aquarium|...: show that page
//   POST /cmd      name=..., arg=...: board commands (radio, vol, alarm, timer, state)
//   GET  /settings      settings page for boards that have one (city, language, radio list...)
//   GET  /api/settings  the settings as text, one key=value per line
//   POST /api/settings  the same text in the body (needs header X-Phosphor: 1); saved and applied at once
//   POST /beep     f=Hz, ms=duration, vol=0-100: test tone on the speaker
//   POST /update   multipart firmware .bin            (X-Token header)
//   POST /assets   multipart asset pack (build/assets.bin), restarts (X-Token header)
//   POST /name     name=phosphor-desk, restarts          (X-Token header)
//   POST /wifi-reset  forget Wi-Fi, restarts to setup (X-Token header)

#include <mdns.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "Str.h"
#include <esp_log.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_ota_ops.h>
#include "Prefs.h"
#include <esp_mac.h>
#include <esp_sntp.h>
#include <time.h>
#include <algorithm>
#include <atomic>
#include "net.h"
#include "DateTime.h"
#include "Loop.h"
#include "../hal/board.h"
#include "../hal/rtc.h"
#include "DeviceApi.h"
#include "HttpServer.h"
#include "Assets.h"
#include "Diag.h"
#include "Improv.h"
#include "Portal.h"
#include "Wifi.h"
#include "Watchdog.h"
#include "state.h"
#include "TimeZone.h"
#include "PowerLog.h"
#include "UpdateCheck.h"
#if __has_include("../../secrets.h")
#include "../../secrets.h"
#endif
#ifndef OTA_TOKEN
#define OTA_TOKEN ""  // no secrets.h: OTA and the admin endpoints stay disabled
#endif

#define TZ_ISTANBUL "<+03>-3"
#define WIFI_RETRY_MS 30000
#define CONNECT_TIMEOUT_MS 20000
#define JOIN_TRIES 4              // joins of the saved network at boot before the portal
#define JOIN_RETRY_PAUSE_MS 2000  // between them
#define PORTAL_TIMEOUT_MS 180000

static Prefs prefs;
// The firmware upload in progress (POST /update): the slot it goes to, its handle, and the first error, if any.
static const esp_partition_t *ota_part = nullptr;
static esp_ota_handle_t ota_h = 0;
static esp_err_t ota_err = ESP_OK;
static bool services_started = false;
static int64_t time_synced_ms = 0;  // when the RTC last got NTP time; 0 before the first answer
// Why the RTC should get the system time again, as bits: set by the SNTP callback (lwIP's task) or a new time zone,
// taken all at once by syncTime() in the main loop with exchange(), so no request is lost or taken twice.
enum : uint32_t { SYNC_NTP = 1, SYNC_ZONE = 2 };
static std::atomic<uint32_t> sync_wanted{ 0 };
// The core builds with -mdisable-hardware-atomics, so exchange() and fetch_or() are calls to __atomic_*_4 in IDF's
// newlib. For a variable in internal RAM, as this one, they are an S32C1I compare-and-swap loop without a lock.
static const int32_t RTC_OFF_UNKNOWN = INT32_MIN;
static int32_t rtc_off = RTC_OFF_UNKNOWN;  // the UTC offset the RTC's local time was last written under (NVS "rtc_off")
static TickType_t last_retry = 0;  // when Net_Loop last tried the saved network
static NetUi net_ui;
static std::string dev_name;  // set once in Net_Begin (a new name restarts the board)

static bool assets_ok = false;  // the asset pack upload of the current request so far
static bool assets_busy = false;      // the UI task did not release the pack in time: nothing was unmapped
static bool assets_released = false;  // the UI task holds nothing in the pack (until restoreAssets)
static uint8_t *upload_buf = nullptr;
static size_t upload_len = 0;
static bool upload_overflow = false;

static std::string macSuffix()
{
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char text[8];
  snprintf(text, sizeof(text), "%02x%02x", mac[4], mac[5]);
  return text;
}

static std::string defaultName()
{
  return "phosphor-" + macSuffix();
}

static std::string apName()
{
  std::string suffix = macSuffix();
  str::upper(suffix);
  return "Phosphor-Setup-" + suffix;
}

// Lowercase a-z, 0-9 and '-' only, as mDNS names need.
static std::string sanitizeName(std::string raw)
{
  str::trim(raw);
  str::lower(raw);
  std::string out;
  for (size_t i = 0; i < raw.length() && out.length() < 31; i++) {
    char c = raw[i];
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
      out += c;
    } else if ((c == '-' || c == '_' || c == ' ') && out.length() && !out.ends_with("-")) {
      out += '-';
    }
  }
  while (out.ends_with("-")) {
    out.pop_back();
  }
  return out.length() ? out : defaultName();
}

// The X-Token of the request being handled; its headers stay readable at every stage of it, uploads included.
static bool authorized(http::Req &r)
{
  return strlen(OTA_TOKEN) > 0 && r.header("X-Token") == OTA_TOKEN;
}

// The "Updating" notice of /update and /assets. Drawing belongs to the main loop (LVGL is single-owner), which keeps
// running while the upload streams in the HTTP task: the notice is asked for before the upload starts (http::on's
// before hook), drawn by the loop on its next pass (Net_Loop), and kept there, with no page rendered over it, while
// the upload moves and for NOTICE_HOLD_MS after its last piece. The wait for the loop is bounded; if it runs out, the
// upload goes ahead without the notice.
constexpr int NOTICE_WAIT_MS = 500;
constexpr int64_t NOTICE_HOLD_MS = 3000;
static std::atomic<const char *> notice_line{ nullptr };
static std::atomic<uint32_t> notice_asked{ 0 }, notice_shown{ 0 };
static std::atomic<uint32_t> upload_moves{ 0 };  // pieces of an upload received (HTTP task), for the hold
static int64_t notice_hold_until_ms = 0;  // loop only

static void askUpdateNotice(http::Req &r, const char *line)
{
  if (!authorized(r)) {
    return;  // an unauthorized request changes nothing on the screen either
  }
  notice_line.store(line, std::memory_order_relaxed);
  uint32_t n = notice_asked.fetch_add(1, std::memory_order_release) + 1;
  Loop_Wake();
  for (int waited = 0; waited < NOTICE_WAIT_MS && notice_shown.load(std::memory_order_acquire) != n; waited += 10) {
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

bool Net_NoticeHeld()
{
  return (esp_timer_get_time() / 1000) < notice_hold_until_ms;
}

// ttl in seconds, at most 30 days; 0 (or none, or negative) = until a tap.
static uint32_t ttlOf(http::Req &r)
{
  return (uint32_t)std::clamp(atol(r.arg("ttl").c_str()), 0L, 30L * 86400);
}

// A request the UI task did not take in time (its queue full or its loop busy): nothing was done.
static void busy(http::Req &r)
{
  r.send(503, "text/plain", "busy, try again\n");
}

static const char CONTROL_PAGE[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Phosphor</title>
<style>
body{font:16px/1.5 -apple-system,system-ui,sans-serif;max-width:460px;margin:24px auto;padding:0 16px;color:#1d1c1a;background:#f4f2ec}
h1{font-size:20px;margin:0 0 4px}small{color:#6b6860}
section{background:#fff;border:1px solid #dedbd2;border-radius:10px;padding:14px;margin:16px 0}
textarea,input[type=text]{width:100%;box-sizing:border-box;font:inherit;padding:8px;border:1px solid #cfccc2;border-radius:6px}
button{font:inherit;padding:8px 14px;border:0;border-radius:6px;background:#1d1c1a;color:#fff;margin-top:8px;cursor:pointer}
#msg{min-height:1.5em;color:#6b6860}
a{color:#1d1c1a}
</style></head><body>
<h1 id="name">Phosphor</h1><small id="info"></small>
<section><b>Send text</b>
<input type="text" id="title" placeholder="Title (optional)" style="margin-top:8px">
<textarea id="text" rows="4" placeholder="What should the screen say?" style="margin-top:8px"></textarea>
<button onclick="sendText()">Send</button> <button onclick="post('/clock')">Back to clock</button></section>
<section><b>Settings</b><br><small>City, language, clock, timers, radio stations, pages</small><br><a href="/settings">Open the settings page</a></section>
<div id="msg"></div>
<script>
const $=id=>document.getElementById(id);
function say(t){$('msg').textContent=t}
async function post(url,body){const r=await fetch(url,{method:'POST',body});say(r.ok?'Sent':'Error: '+await r.text())}
function sendText(){const p=new URLSearchParams({text:$('text').value,title:$('title').value});post('/text',p)}
fetch('/status').then(r=>r.json()).then(s=>{$('name').textContent=s.name+'.local';
const climate=s.temp_c||s.humidity?` · ${s.temp_c.toFixed(1)}° · ${Math.round(s.humidity)}% humidity`:'';
$('info').textContent=`${s.ip}${climate} · firmware ${s.fw}`});
</script></body></html>)HTML";

// The page names of /status and POST /page, in the order of the page ids (DEVICE_PAGE_COUNT, core/DeviceApi.h).
static const char *const MODE_NAMES[] = { "clock", "info", "message", "image", "aquarium", "aquarium-night", "radio", "weather", "timer", "snow", "fire", "sea", "study", "wave", "lava", "hourglass", "settings", "tools", "play", "app" };
static_assert(sizeof(MODE_NAMES) / sizeof(MODE_NAMES[0]) == (size_t)DEVICE_PAGE_COUNT, "MODE_NAMES must match the page ids");

static void sendStatus(http::Req &r)
{
  char json[960];
  DeviceStatus st = deviceApi().status();  // published by the UI task
  const char *mode = st.mode >= 0 && st.mode < DEVICE_PAGE_COUNT ? MODE_NAMES[st.mode] : "";
  uint32_t uh0, uh1;
  UpdateCheck_Heap(uh0, uh1);
  std::string extra = deviceApi().statusExtra();  // atomics only (motion)
  int volume = st.volume;  // -1: no speaker (yet: the radio is not up)
  snprintf(json, sizeof(json),
           "{\"name\":\"%s\",\"fw\":\"%s\",\"ip\":\"%s\",\"rssi\":%d,\"mode\":\"%s\","
           "\"temp_c\":%.2f,\"humidity\":%.1f,\"battery_v\":%.2f,\"uptime_s\":%lu,"
           "\"heap_free\":%u,\"psram_free\":%u,\"update\":\"%s\",\"update_heap\":[%u,%u],\"update_code\":%d,"
           "\"model\":\"%s\",\"width\":%d,\"height\":%d,\"format\":\"%s\",\"speaker\":%s,\"volume\":%d,\"inverted\":%s,\"display\":%d,\"brightness\":%d,\"dim\":%d,\"reset\":\"%s\",\"board_rev\":\"%s\"%s}",
           st.name, FW_VERSION, Net_Ip().c_str(), Net_Rssi(), mode,
           isnan(st.temp_c) ? 0.0 : st.temp_c, isnan(st.humidity) ? 0.0 : st.humidity, st.battery_v,
           (unsigned long)((esp_timer_get_time() / 1000) / 1000), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), UpdateCheck_Newer().c_str(), (unsigned)uh0, (unsigned)uh1, UpdateCheck_Code(),
           hal::board::MODEL, hal::board::WIDTH, hal::board::HEIGHT, hal::board::FRAME_FORMAT,
           volume >= 0 ? "true" : "false", volume >= 0 ? volume : 70, "false", st.display, st.brightness, st.dim,
           Watchdog_ResetReason(), hal::board::revision(), extra.c_str());
  r.send(200, "application/json", json);
}

static void restartSoon(http::Req &r, const char *reply)
{
  r.send(200, "text/plain", reply);
  vTaskDelay(pdMS_TO_TICKS(300));
  esp_restart();
}

static void setupRoutes()
{
  http::on("/", HTTP_GET, [](http::Req &r) {
    r.send(200, "text/html; charset=utf-8", CONTROL_PAGE, strlen(CONTROL_PAGE));
  });

  http::on("/status", HTTP_GET, sendStatus);

  // Not in /status: 40 records are about 2 KB, more than its buffer.
  http::on("/power", HTTP_GET, [](http::Req &r) {
    std::string json = PowerLog_Json(POWERLOG_SLOTS) + "\n";
    r.send(200, "application/json", json.c_str(), json.length());
  });

  // Runtime counters (frames, loop wake-ups, radio underruns, heap, task stacks and CPU): see core/Diag.h.
  http::on("/diag", HTTP_GET, [](http::Req &r) {
    std::string json = diag::json(MODE_NAMES, sizeof(MODE_NAMES) / sizeof(MODE_NAMES[0]));
    r.send(200, "application/json", json.c_str(), json.length());
  });

  // The pushed image, or the last frame the UI completed (02-target-architecture.md 4.6), copied by the UI task into
  // this request's own buffer between two refreshes.
  http::on("/screen", HTTP_GET, [](http::Req &r) {
    static uint8_t *shot = nullptr;
    if (!shot) shot = (uint8_t *)heap_caps_malloc(hal::board::FRAME_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ApiResult res = shot ? deviceApi().snapshot(shot) : ApiResult::Invalid;
    if (res == ApiResult::Busy) {
      busy(r);
      return;
    }
    if (res != ApiResult::Ok) {
      r.send(404, "text/plain", "local page on screen, no frame\n");
      return;
    }
    r.send(200, "application/octet-stream", (const char *)shot, hal::board::FRAME_BYTES);
  });

  http::on("/text", HTTP_POST, [](http::Req &r) {
    std::string text = r.hasArg("text") ? r.arg("text") : r.arg("plain");
    str::trim(text);
    if (!text.length()) {
      r.send(400, "text/plain", "text missing\n");
      return;
    }
    if (deviceApi().showMessage(text, r.arg("title"), ttlOf(r)) != ApiResult::Ok) {
      busy(r);
      return;
    }
    r.send(200, "text/plain", "OK\n");
  });

  http::on("/image", HTTP_POST, [](http::Req &r) {
      uint8_t *image = deviceApi().imageBuffer();  // this request's until handed over
      if (!image) {
        busy(r);
        return;
      }
      bool ok = !upload_overflow && upload_buf && upload_len == hal::board::FRAME_BYTES;  // the panel's format, whole
      if (ok) memcpy(image, upload_buf, upload_len);
      if (!ok) {
        r.send(400, "text/plain", "not a frame for this board\n");
        return;
      }
      if (deviceApi().showImage(image, ttlOf(r)) != ApiResult::Ok) {
        busy(r);
        return;
      }
      r.send(200, "text/plain", "OK\n");
    },
    [](http::Req &r, http::Upload &up) {
      const size_t cap = hal::board::FRAME_BYTES + 512;
      if (up.status == http::UploadStatus::Start) {
        if (!upload_buf) {
          upload_buf = (uint8_t *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        }
        upload_len = 0;
        upload_overflow = false;
      } else if (up.status == http::UploadStatus::Write && upload_buf) {
        if (upload_len + up.currentSize > cap) {
          upload_overflow = true;
        } else {
          memcpy(upload_buf + upload_len, up.buf, up.currentSize);
          upload_len += up.currentSize;
        }
      }
    });

  // Backlight: POST /brightness?pct=5..100; GET reads it. Boards without a backlight answer 501.
  static const http::Handler brightnessRoute = [](http::Req &r) {
    int now = -1;
    ApiResult res = deviceApi().brightness(r.hasArg("pct") ? std::max(0L, atol(r.arg("pct").c_str())) : -1, now);
    if (res == ApiResult::Busy) {
      busy(r);
      return;
    }
    if (res != ApiResult::Ok) {
      r.send(501, "text/plain", "no backlight\n");
      return;
    }
    r.send(200, "text/plain", std::to_string(now) + "\n");
  };
  http::on("/brightness", HTTP_GET, brightnessRoute);
  http::on("/brightness", HTTP_POST, brightnessRoute);

  // Screen off/on (the board keeps running): POST /display?on=0|1; GET reads it. 501 where the board cannot.
  static const http::Handler displayRoute = [](http::Req &r) {
    int now = -1;
    ApiResult res = deviceApi().display(r.hasArg("on") ? (atol(r.arg("on").c_str()) != 0) : -1, now);
    if (res == ApiResult::Busy) {
      busy(r);
      return;
    }
    if (res != ApiResult::Ok) {
      r.send(501, "text/plain", "no display control\n");
      return;
    }
    r.send(200, "text/plain", std::to_string(now) + "\n");
  };
  http::on("/display", HTTP_GET, displayRoute);
  http::on("/display", HTTP_POST, displayRoute);

  http::on("/beep", HTTP_POST, [](http::Req &r) {
    int vol = r.hasArg("vol") ? std::clamp((int)atol(r.arg("vol").c_str()), 0, 100) : -1;  // not saved
    int ms = r.hasArg("ms") ? atol(r.arg("ms").c_str()) : 300;
    ApiResult res = deviceApi().beep(vol, r.hasArg("f") ? atol(r.arg("f").c_str()) : 880, std::clamp(ms, 20, 5000));
    if (res == ApiResult::Busy) {
      busy(r);
      return;
    }
    if (res != ApiResult::Ok) {
      r.send(501, "text/plain", "no speaker\n");
      return;
    }
    r.send(200, "text/plain", "OK\n");
  });

  // Any page by name (see MODE_NAMES); the board's own pages included.
  http::on("/page", HTTP_POST, [](http::Req &r) {
    std::string name = r.arg("name");
    for (int i = 0; i < (int)(sizeof(MODE_NAMES) / sizeof(MODE_NAMES[0])); i++) {
      if (name == MODE_NAMES[i]) {
        if (deviceApi().showPage(i) != ApiResult::Ok) {
          busy(r);
          return;
        }
        r.send(200, "text/plain", "OK\n");
        return;
      }
    }
    r.send(400, "text/plain", "unknown page\n");
  });

  // Board commands (the bar gadget: radio, vol, alarm, timer); the board answers with JSON or an error line.
  http::on("/settings", HTTP_GET, [](http::Req &r) {
    const char *page = deviceApi().settingsPage();
    if (!page) {
      r.send(404, "text/plain", "no settings on this board\n");
      return;
    }
    r.send(200, "text/html; charset=utf-8", page, strlen(page));
  });

  http::on("/api/settings", HTTP_GET, [](http::Req &r) {
    std::string text;
    if (deviceApi().settingsText(text) != ApiResult::Ok) {
      busy(r);
      return;
    }
    r.send(200, "text/plain; charset=utf-8", text);
  });

  http::on("/api/settings", HTTP_POST, [](http::Req &r) {
    // A custom header cannot be sent cross-site without a CORS preflight (which this server never approves), so a web
    // page on some other site cannot rewrite the settings through the visitor's browser.
    if (!r.hasHeader("X-Phosphor")) {
      r.send(403, "text/plain", "missing X-Phosphor header\n");
      return;
    }
    std::string err;
    ApiResult res = deviceApi().applySettings(r.arg("plain"), err);
    if (res == ApiResult::Busy) {
      busy(r);
    } else if (res == ApiResult::Ok) {
      r.send(200, "text/plain; charset=utf-8", "OK\n");
    } else {
      r.send(400, "text/plain; charset=utf-8", (err.length() ? err : std::string("not supported")) + "\n");
    }
  });

  http::on("/cmd", HTTP_POST, [](http::Req &r) {
    // battsim can switch the board off: like the settings, not from a page in a browser (a form cannot set headers)
    if (r.arg("name") == "battsim" && !r.hasHeader("X-Phosphor")) {
      r.send(403, "text/plain", "missing X-Phosphor header\n");
      return;
    }
    std::string reply;
    if (deviceApi().command(r.arg("name"), r.arg("arg"), reply) == ApiResult::Busy) {
      busy(r);
      return;
    }
    if (reply.length()) {
      r.send(200, "application/json", reply + "\n");
    } else {
      r.send(400, "text/plain", "unknown command\n");
    }
  });

  http::on("/clock", HTTP_POST, [](http::Req &r) {
    if (deviceApi().showPage(-1) != ApiResult::Ok) {
      busy(r);
      return;
    }
    r.send(200, "text/plain", "OK\n");
  });

  http::on("/update", HTTP_POST, [](http::Req &r) {
      if (!authorized(r)) {
        r.send(401, "text/plain", "unauthorized\n");
        return;
      }
      if (!r.uploadDone()) {
        r.send(400, "text/plain", "no firmware file\n");
        return;
      }
      if (ota_err != ESP_OK) {
        char msg[48];
        int len = snprintf(msg, sizeof(msg), "%s\n", esp_err_to_name(ota_err));
        r.send(500, "text/plain", msg, len);
        deviceApi().redraw();
        return;
      }
      restartSoon(r, "OK, restarting\n");
    },
    [](http::Req &r, http::Upload &up) {
      if (!authorized(r)) {
        return;  // nothing of an unauthorized request touches the flash
      }
      if (up.status == http::UploadStatus::Start) {
        if (ota_h) esp_ota_abort(ota_h);  // an earlier upload left open
        ota_h = 0;
        ota_part = esp_ota_get_next_update_partition(nullptr);
        // Sequential writes: each sector is erased just before it is written, as Arduino's Update did, instead of
        // erasing the whole 4.5 MB slot up front while the request stands still.
        ota_err = ota_part ? esp_ota_begin(ota_part, OTA_WITH_SEQUENTIAL_WRITES, &ota_h) : ESP_ERR_NOT_FOUND;
        if (ota_err != ESP_OK) ota_h = 0;
      } else if (up.status == http::UploadStatus::Write) {
        upload_moves.fetch_add(1, std::memory_order_relaxed);
        if (ota_h && ota_err == ESP_OK) ota_err = esp_ota_write(ota_h, up.buf, up.currentSize);
      } else if (up.status == http::UploadStatus::End) {
        if (ota_h && ota_err == ESP_OK) {
          ota_err = esp_ota_end(ota_h);  // checks the image (header, length, hash)
          if (ota_err == ESP_OK) ota_err = esp_ota_set_boot_partition(ota_part);
        } else if (ota_h) {
          esp_ota_abort(ota_h);
        }
        ota_h = 0;
      } else if (up.status == http::UploadStatus::Aborted) {
        if (ota_h) esp_ota_abort(ota_h);  // the connection broke: drop the half image, the next upload starts afresh
        ota_h = 0;
      }
    },
    [](http::Req &r) { askUpdateNotice(r, "Installing new firmware..."); });

  http::on("/assets", HTTP_POST, [](http::Req &r) {
      if (!authorized(r)) {
        r.send(401, "text/plain", "unauthorized\n");
        return;
      }
      if (!r.uploadDone()) {
        r.send(400, "text/plain", "no asset pack file\n");
        return;
      }
      if (!assets_ok) {
        if (assets_released) deviceApi().restoreAssets();  // the old pack, when it is still there, comes back
        assets_released = false;
        r.send(assets_busy ? 503 : 500, "text/plain",
               assets_busy ? "busy, try again\n" : "asset pack not written (no assets partition, or the pack is invalid)\n");
        deviceApi().redraw();
        return;
      }
      restartSoon(r, "OK, restarting\n");
    },
    [](http::Req &r, http::Upload &up) {
      if (!authorized(r)) {
        return;  // nothing of an unauthorized request touches the flash
      }
      if (up.status == http::UploadStatus::Start) {
        // Nothing may still point into the pack when it is unmapped (02 4.4): the UI task drops it first, or nothing
        // is unmapped and the request answers 503.
        assets_busy = !assets_released && deviceApi().releaseAssets() != ApiResult::Ok;
        assets_released = assets_released || !assets_busy;
        assets_ok = !assets_busy && assets::writeBegin();
      } else if (up.status == http::UploadStatus::Write) {
        upload_moves.fetch_add(1, std::memory_order_relaxed);
        if (assets_ok) assets_ok = assets::write(up.buf, up.currentSize);
      } else if (up.status == http::UploadStatus::End) {
        assets_ok = assets_ok && assets::writeEnd();
      } else if (up.status == http::UploadStatus::Aborted) {
        assets_ok = false;
      }
    },
    [](http::Req &r) { askUpdateNotice(r, "Installing pictures..."); });

  http::on("/name", HTTP_POST, [](http::Req &r) {
    if (!authorized(r)) {
      r.send(401, "text/plain", "unauthorized\n");
      return;
    }
    std::string name = sanitizeName(r.arg("name"));
    prefs.putString("name", name.c_str());
    restartSoon(r, ("OK, new name " + name + ".local, restarting\n").c_str());
  });

  http::on("/wifi-reset", HTTP_POST, [](http::Req &r) {
    if (!authorized(r)) {
      r.send(401, "text/plain", "unauthorized\n");
      return;
    }
    r.send(200, "text/plain", "OK, opening setup portal\n");
    vTaskDelay(pdMS_TO_TICKS(300));
    Net_ResetWifi();
  });

  http::notFound([](http::Req &r) {
    r.send(404, "text/plain", "not found\n");
  });
}

static void startServices()
{
  if (mdns_init() == ESP_OK) {
    mdns_hostname_set(dev_name.c_str());
    mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
    mdns_service_txt_item_set("_http", "_tcp", "device", "phosphor");
  }
  sntp_set_time_sync_notification_cb([](struct timeval *) {  // lwIP's task: no I2C, no printing, no waiting
    sync_wanted.fetch_or(SYNC_NTP);
  });
  setenv("TZ", prefs.getString("tz", TZ_ISTANBUL).c_str(), 1);
  tzset();
  if (esp_sntp_enabled()) esp_sntp_stop();
  esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
  esp_sntp_setservername(0, "pool.ntp.org");
  esp_sntp_setservername(1, "time.google.com");
  esp_sntp_init();
  setupRoutes();
  if (!http::begin(80)) ESP_LOGE("http", "server did not start");
  services_started = true;
  ESP_LOGI("net", "online: http://%s.local  (%s)", dev_name.c_str(), Net_Ip().c_str());
}

// Copies NTP time into the RTC so the clock stays right offline. Only after an answer from the server: after a software
// restart (OTA, settings) the system clock still runs, but on the internal RC oscillator over the restart, so it may be
// minutes off until SNTP sets it; copied then, the RTC kept that error until the next copy.
static void syncTime()
{
  if (!sync_wanted.exchange(0)) {
    return;
  }
  time_t secs = time(nullptr);
  struct tm t;
  localtime_r(&secs, &t);
  if (t.tm_year < 124) {
    return;
  }
  hal::rtc::set({ t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec });
  int off = tz_offsetAt(secs);
  rtc_off = off;
  if (prefs.getInt("rtc_off", RTC_OFF_UNKNOWN) != off) prefs.putInt("rtc_off", off);
  time_synced_ms = (esp_timer_get_time() / 1000) | 1;
  ESP_LOGI("time", "RTC synced from NTP: %02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
}

void Net_Begin(bool force_portal, const NetUi &ui)
{
  prefs.begin("rlcd", false);
  rtc_off = prefs.getInt("rtc_off", RTC_OFF_UNKNOWN);
  // The zone before any network: Net_ZoneCheck needs it after a restart without Wi-Fi (startServices sets it again).
  setenv("TZ", prefs.getString("tz", TZ_ISTANBUL).c_str(), 1);
  tzset();
  net_ui = ui;
  dev_name = prefs.getString("name", defaultName().c_str());
  net_ui.named(dev_name.c_str());

  Wifi_Begin(dev_name.c_str());
  if (force_portal) {
    Wifi_Disconnect(true);
  }
  bool saved = Wifi_HasSaved();
  if (saved) {  // the saved network first; the portal only when it does not answer
    // A join that ends without an address (an access point that missed our authentication frames reports the same
    // AUTH_EXPIRE as a wrong password would) is tried again after a pause, up to JOIN_TRIES times within
    // CONNECT_TIMEOUT_MS, before the portal opens.
    int tries = 1;
    Wifi_Reconnect();
    TickType_t t0 = xTaskGetTickCount(), ended = 0;
    while (xTaskGetTickCount() - t0 < pdMS_TO_TICKS(CONNECT_TIMEOUT_MS) && !Net_Connected()) {
      if (Wifi_State() != WifiState::Connecting) {
        if (tries >= JOIN_TRIES || Improv_Busy()) break;
        if (!ended) ended = xTaskGetTickCount();
        if (xTaskGetTickCount() - ended >= pdMS_TO_TICKS(JOIN_RETRY_PAUSE_MS)) {
          ESP_LOGW("net", "Wi-Fi join %d of %d", tries + 1, JOIN_TRIES);
          ended = 0;
          tries++;
          Wifi_Reconnect();
        }
      }
      Improv_Poll();
      vTaskDelay(pdMS_TO_TICKS(20));
    }
  }

  std::string name = dev_name;
  if (!Net_Connected()) {
    // Never configured: keep the portal open until someone sets it up.
    // Configured but the network is down: give up after 3 minutes and keep retrying in the background.
    // The web installer can still set the Wi-Fi over USB (Improv) while the portal is open.
    Portal_Start(apName().c_str(), dev_name);
    net_ui.setup(apName().c_str());
    TickType_t t0 = xTaskGetTickCount();
    while (!(Net_Connected() && !Improv_Busy()) && !(saved && xTaskGetTickCount() - t0 > pdMS_TO_TICKS(PORTAL_TIMEOUT_MS))) {
      std::string ssid, pass, form_name;
      if (Portal_Saved(ssid, pass, form_name)) {
        name = sanitizeName(form_name);
        Wifi_Connect(ssid, pass);  // a failed join leaves the portal open for another try
      }
      Improv_Poll();
      vTaskDelay(pdMS_TO_TICKS(5));
    }
    Portal_Stop();
    last_retry = xTaskGetTickCount();
  }

  if (name != dev_name) {
    prefs.putString("name", name.c_str());
    net_ui.notice("Saved", (name + ".local").c_str());
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
  }
  if (Net_Connected()) {
    startServices();
  }
  net_ui.redraw();
}

void Net_Loop()
{
  static uint32_t moves = 0;
  uint32_t asked = notice_asked.load(std::memory_order_acquire);
  if (asked != notice_shown.load(std::memory_order_relaxed)) {
    net_ui.notice("Updating", notice_line.load(std::memory_order_relaxed));
    notice_hold_until_ms = (esp_timer_get_time() / 1000) + NOTICE_HOLD_MS;
    notice_shown.store(asked, std::memory_order_release);
  } else if (notice_hold_until_ms && upload_moves.load(std::memory_order_relaxed) != moves) {
    moves = upload_moves.load(std::memory_order_relaxed);
    notice_hold_until_ms = (esp_timer_get_time() / 1000) + NOTICE_HOLD_MS;  // the upload still moves
  } else if (notice_hold_until_ms && !Net_NoticeHeld()) {
    notice_hold_until_ms = 0;
    net_ui.redraw();  // the upload is over (or never came): the page comes back
  }
  Improv_Poll();
  static TickType_t last_zone_check = 0;
  if (xTaskGetTickCount() - last_zone_check > pdMS_TO_TICKS(60000)) {
    last_zone_check = xTaskGetTickCount();
    Net_ZoneCheck();
  }
  if (Net_Connected()) {
    if (!services_started) {
      startServices();
    }
    syncTime();
  } else if (!Improv_Busy() && Wifi_State() != WifiState::Connecting && Wifi_State() != WifiState::Off &&
             xTaskGetTickCount() - last_retry > pdMS_TO_TICKS(WIFI_RETRY_MS)) {
    last_retry = xTaskGetTickCount();
    Wifi_Reconnect();  // retries the saved network
  }
}

void Net_Sleep(bool asleep)
{
  if (asleep) {
    Wifi_Stop();
  } else {
    Wifi_Start();
    last_retry = xTaskGetTickCount();
  }
}

bool Net_Connected()
{
  return Wifi_Connected();
}

std::string Net_Ip()
{
  return Wifi_Ip();
}

int Net_Rssi()
{
  return Wifi_Rssi();
}

void Net_ResetWifi()
{
  Wifi_Disconnect(true);
  esp_restart();
}

void Net_SetTimezone(const char *posix_tz)
{
  if (prefs.getString("tz", "") != posix_tz) prefs.putString("tz", posix_tz);
  setenv("TZ", posix_tz, 1);
  tzset();
  if (time_synced_ms) sync_wanted.fetch_or(SYNC_ZONE);  // the system clock has NTP time: copy it again, in the new zone
  ESP_LOGI("time", "time zone: %s", posix_tz);
}

static DateTime rtcNow()
{
  hal::rtc::Time t = hal::rtc::now();
  return { t.year, t.month, t.day, t.hour, t.minute, t.second };
}

// The RTC holds local time written under rtc_off. If the zone's daylight saving changed since (the Wi-Fi was off all night,
// so no NTP answer could say so), the same instant has another local time now: move the RTC to it.
void Net_ZoneCheck()
{
  const char *tz = getenv("TZ");
  if (rtc_off == RTC_OFF_UNKNOWN || !tz || !strchr(tz, ',')) return;  // only a TZ with daylight saving rules can shift
  hal::rtc::Time n = hal::rtc::now();
  if (n.year < 2024 || n.month < 1 || n.month > 12 || n.day < 1) return;  // no valid RTC reading: leave it alone
  int new_off;
  struct tm t;
  if (!tz_rtcShift(n.year, n.month, n.day, n.hour, n.minute, n.second, rtc_off, new_off, t)) return;
  hal::rtc::set({ t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec });
  ESP_LOGI("time", "RTC moved to %02d:%02d:%02d (offset %+d s -> %+d s)", t.tm_hour, t.tm_min, t.tm_sec, rtc_off, new_off);
  PowerLog_Add(PowerEvent::DstShift, rtcNow(), 0, 255, 0, (uint16_t)(new_off / 60 + 1440), (uint16_t)(rtc_off / 60 + 1440));
  rtc_off = new_off;
  prefs.putInt("rtc_off", new_off);
}

void Net_ForgetRtcZone()
{
  rtc_off = RTC_OFF_UNKNOWN;
  Prefs p;  // main calls this before Net_Begin has opened the shared handle
  if (p.begin("rlcd", false)) {
    p.remove("rtc_off");
    p.end();
  }
}
