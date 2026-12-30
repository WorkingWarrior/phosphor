// DeviceApi (src/core/DeviceApi.h) in the composition root: the HTTP side posts to the UI command queue
// (src/ui/ui_cmd.h) and waits a bounded time; the UI side runs the commands at the top of the main loop, where the
// page state, LVGL and the board's own pages belong (architecture/gui-lvgl/02-target-architecture.md 4.4, 4.5).

#include "device_api.h"

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <string.h>
#include "../src/core/Assets.h"
#include <stdio.h>
#include "../src/core/Loop.h"
#include "../src/app/display_policy.h"
#include "../src/app/power.h"
#include "../src/app/motion/Motion.h"
#include "../src/app/radio/Radio.h"
#include "../src/app/settings/Settings.h"
#include "../src/hal/board.h"
#include "../src/model/ui_model.h"
#include "../src/core/DeviceApi.h"
#include "../src/core/PortLocks.h"
#include "../src/core/Snapshot.h"
#include "../src/core/state.h"
#include "../src/ui/ui_cmd.h"
#include "../src/ui/scenes/retro_scene.h"
#include "../src/ui/runtime/runtime.h"
#include "../src/ui/screens/input.h"

static_assert((int)model::Page::App + 1 == DEVICE_PAGE_COUNT, "the page ids of core/DeviceApi.h are model::Page");

namespace {

using model::Page;
using ui::cmd::Cmd;
using ui::cmd::Kind;
using ui::cmd::Strings;

// Bounds of the requester's wait (02 4.4): a command 250 ms, a screen copy 500 ms, the asset release 1 s. Applying
// the settings writes them to flash in the UI task, which can take longer.
constexpr uint32_t CMD_MS = 250, SNAPSHOT_MS = 500, ASSETS_MS = 1000, SETTINGS_MS = 2000;

// The one reply slot. The requester (HTTP) owns it except between the UI task's begin() and finish().
struct Reply {
  ui::cmd::Handoff h;
  std::string text;
  int value = 0;
  void *back = nullptr;  // Image: the buffer that was shown before
};
Reply reply;
// Given by the UI task after each finish(). Created on first use (a function-local static is initialised once).
SemaphoreHandle_t doneSem()
{
  static SemaphoreHandle_t s = xSemaphoreCreateBinary();
  return s;
}
RtosMutex requester;  // one request at a time: the slot has one owner (the server runs one handler at a time anyway)

struct Hold {
  Hold() { requester.lock(); }
  ~Hold() { requester.unlock(); }
};

// The payload of a command, freed by whoever has it last: the UI task once it has taken the command, the sender if the
// queue refused it. Buffers (Image, Snapshot) are the requester's and are not freed here.
void drop(const Cmd &c)
{
  if (c.kind == Kind::Command || c.kind == Kind::Text || c.kind == Kind::ApplySettings) delete (Strings *)c.payload;
}

// Posts c and waits up to ms for the UI task to run it. false (Busy): the queue was full or the wait ran out, and the
// command will never act or touch the slot or its payload buffer.
bool call(Cmd c, uint32_t ms)
{
  uint32_t gen;
  if (!doneSem() || !reply.h.claim(gen)) {  // never busy here: every call ends in Done or Cancelled
    drop(c);
    return false;
  }
  c.gen = gen;
  if (!ui::cmd::post(c)) {
    reply.h.cancel(gen);
    drop(c);
    return false;
  }
  Loop_Wake();
  if (xSemaphoreTake(doneSem(), pdMS_TO_TICKS(ms)) == pdTRUE) return true;
  if (reply.h.cancel(gen)) return false;
  // The UI task is running it (or has just finished): the run is bounded, wait for its end before the slot is reused.
  xSemaphoreTake(doneSem(), portMAX_DELAY);
  return true;
}

Cmd make(Kind k, int32_t a = 0, int32_t b = 0, int32_t c = 0, void *payload = nullptr) { return Cmd{ k, a, b, c, payload, 0 }; }

int64_t untilMs(uint32_t ttl_s) { return ttl_s ? (esp_timer_get_time() / 1000) + int64_t(ttl_s) * 1000 : 0; }

// UI task: one command.
void run(const Cmd &c)
{
  namespace display = app::display;
  switch (c.kind) {
    case Kind::Command: {
      auto *s = (Strings *)c.payload;
      if (s->a == "touch") reply.text = ui::screens::injectTouch(s->b);
      else if (s->a == "battsim") reply.text = app::power().battsim(s->b);
      else reply.text = model::pages::command(s->a, s->b);
      break;
    }
    case Kind::Page:
      model::nav().page = (model::Page)c.a;
      model::nav().until_ms = 0;
      state.dirty = true;
      break;
    case Kind::Home:
      model::nav().page = model::nav().home;
      model::nav().until_ms = 0;
      state.dirty = true;
      break;
    case Kind::Text: {
      auto *s = (Strings *)c.payload;
      model::nav().message = std::move(s->a);
      model::nav().message_title = std::move(s->b);
      model::nav().until_ms = untilMs(c.a);
      model::nav().page = Page::Message;
      state.dirty = true;
      break;
    }
    case Kind::Image:
      reply.back = state.image;
      state.image = (uint8_t *)c.payload;
      model::nav().until_ms = untilMs(c.a);
      model::nav().page = Page::Image;
      state.dirty = true;
      break;
    case Kind::Snapshot: {
      auto *out = (uint8_t *)c.payload;
      if (model::nav().page == Page::Image && state.image) {
        memcpy(out, state.image, hal::board::FRAME_BYTES);  // the pushed image as received (02 4.6)
        reply.value = 1;
      } else {
        // The UI's last completed frame (02 4.6): overlays included, transitions never.
        const uint16_t *frame = ui::frame();
        if (frame) memcpy(out, frame, hal::board::FRAME_BYTES);
        reply.value = frame ? 1 : 0;
      }
      break;
    }
    case Kind::Brightness:
      if (c.a >= 0) display::setBrightness(c.a);
      reply.value = display::brightness();
      break;
    case Kind::Display:
      if (c.a >= 0) display::setOn(c.a != 0);
      reply.value = display::on() ? 1 : 0;
      break;
    case Kind::Beep:
      reply.value = Radio_Ready() ? Radio_Volume() : -1;  // the speaker belongs to the radio (its I2S bus)
      if (reply.value < 0) break;
      if (c.a >= 0) Radio_SetVolume(c.a);  // not saved
      Radio_Beep(c.b, c.c);
      break;
    case Kind::SettingsText:
      reply.text = settings::text();
      break;
    case Kind::ApplySettings: {
      auto *s = (Strings *)c.payload;
      reply.value = settings::apply(s->a, reply.text) ? 1 : 0;
      if (reply.value) state.dirty = true;
      break;
    }
    case Kind::ReleaseAssets:
      // The only readers of the pack keep descriptors into it (RetroScene); pictures on screen are decoded copies.
      assets::release();
      RetroScene_ReleaseAssets();
      break;
    case Kind::RestoreAssets:
      assets::begin();
      state.dirty = true;
      break;
    case Kind::Redraw:
      state.dirty = true;
      break;
  }
}

MuxSnapshot<DeviceStatus, PortMuxLock> status_snapshot;

struct Api : DeviceApi {
  uint8_t *spare = nullptr;  // the image buffer the next POST /image fills (requester's)

  DeviceStatus status() override { return status_snapshot.read(); }

  // Knock diagnostics: knocks since boot, the biggest jump off the baseline (g) in the last ~4 s, accelerometer reads
  // per second.
  std::string statusExtra() override
  {
    char knock[80];
    snprintf(knock, sizeof(knock), ",\"knock_n\":%lu,\"knock_peak\":%.3f,\"imu_hz\":%lu", (unsigned long)Motion_KnockCount(),
             Motion_KnockPeak(), (unsigned long)Motion_ReadRate());
    return knock;
  }

  const char *settingsPage() override { return SETTINGS_PAGE; }

  ApiResult command(const std::string &name, const std::string &arg, std::string &out) override
  {
    Hold h;
    if (!call(make(Kind::Command, 0, 0, 0, new Strings{ name, arg }), CMD_MS)) return ApiResult::Busy;
    out = reply.text;
    return out.empty() ? ApiResult::Invalid : ApiResult::Ok;
  }

  ApiResult showPage(int mode) override
  {
    Hold h;
    return call(mode < 0 ? make(Kind::Home) : make(Kind::Page, mode), CMD_MS) ? ApiResult::Ok : ApiResult::Busy;
  }

  ApiResult showMessage(std::string text, std::string title, uint32_t ttl_s) override
  {
    Hold h;
    auto *s = new Strings{ std::move(text), std::move(title) };
    return call(make(Kind::Text, (int32_t)ttl_s, 0, 0, s), CMD_MS) ? ApiResult::Ok : ApiResult::Busy;
  }

  uint8_t *imageBuffer() override
  {
    Hold h;
    if (!spare) spare = (uint8_t *)heap_caps_malloc(hal::board::FRAME_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return spare;
  }

  ApiResult showImage(uint8_t *buffer, uint32_t ttl_s) override
  {
    Hold h;
    if (!buffer || buffer != spare) return ApiResult::Invalid;
    if (!call(make(Kind::Image, (int32_t)ttl_s, 0, 0, buffer), CMD_MS)) return ApiResult::Busy;  // still ours
    spare = (uint8_t *)reply.back;  // the one shown before is ours now (nullptr: allocated on the next upload)
    return ApiResult::Ok;
  }

  ApiResult snapshot(uint8_t *out) override
  {
    Hold h;
    if (!call(make(Kind::Snapshot, 0, 0, 0, out), SNAPSHOT_MS)) return ApiResult::Busy;
    return reply.value ? ApiResult::Ok : ApiResult::Invalid;
  }

  ApiResult brightness(int pct, int &now) override
  {
    Hold h;
    if (!call(make(Kind::Brightness, pct), CMD_MS)) return ApiResult::Busy;
    now = reply.value;
    return now < 0 ? ApiResult::Unsupported : ApiResult::Ok;
  }

  ApiResult display(int on, int &now) override
  {
    Hold h;
    if (!call(make(Kind::Display, on), CMD_MS)) return ApiResult::Busy;
    now = reply.value;
    return now < 0 ? ApiResult::Unsupported : ApiResult::Ok;
  }

  ApiResult beep(int volume, int hz, int ms) override
  {
    Hold h;
    if (!call(make(Kind::Beep, volume, hz, ms), CMD_MS)) return ApiResult::Busy;
    return reply.value < 0 ? ApiResult::Unsupported : ApiResult::Ok;
  }

  ApiResult settingsText(std::string &out) override
  {
    Hold h;
    if (!call(make(Kind::SettingsText), CMD_MS)) return ApiResult::Busy;
    out = reply.text;
    return ApiResult::Ok;
  }

  ApiResult applySettings(const std::string &body, std::string &err) override
  {
    Hold h;
    if (!call(make(Kind::ApplySettings, 0, 0, 0, new Strings{ body, std::string() }), SETTINGS_MS)) return ApiResult::Busy;
    err = reply.text;
    return reply.value ? ApiResult::Ok : ApiResult::Invalid;
  }

  ApiResult releaseAssets() override
  {
    Hold h;
    return call(make(Kind::ReleaseAssets), ASSETS_MS) ? ApiResult::Ok : ApiResult::Busy;
  }

  // Must happen: the pack stays unmapped (and its readers fall back) until the UI task maps it again, so keep asking.
  void restoreAssets() override
  {
    Hold h;
    while (!call(make(Kind::RestoreAssets), CMD_MS)) vTaskDelay(pdMS_TO_TICKS(50));
  }

  void redraw() override
  {
    Hold h;
    call(make(Kind::Redraw), CMD_MS);  // best effort: a page that is not redrawn now is on the next change
  }
};

Api api;

}  // namespace

DeviceApi &deviceApi() { return api; }

void DeviceApi_Run()
{
  Cmd c;
  while (ui::cmd::take(c)) {
    if (!reply.h.begin(c.gen)) {  // the requester gave up on it: it must not act
      drop(c);
      continue;
    }
    reply.text.clear();
    reply.value = 0;
    reply.back = nullptr;
    run(c);
    drop(c);
    reply.h.finish(c.gen);
    xSemaphoreGive(doneSem());
  }
}

void DeviceApi_Publish()
{
  static DeviceStatus last;
  static bool published = false;
  DeviceStatus s;
  memset(&s, 0, sizeof(s));  // padding included, for the comparison
  strlcpy(s.name, state.name.c_str(), sizeof(s.name));
  s.mode = (int)model::nav().page;
  s.temp_c = state.temp_c;
  s.humidity = state.humi;
  s.battery_v = state.batt_v;
  s.volume = Radio_Ready() ? Radio_Volume() : -1;
  s.display = app::display::on() ? 1 : 0;
  s.brightness = app::display::brightness();
  s.dim = app::display::dim();
  if (published && memcmp(&s, &last, sizeof(s)) == 0) return;
  memcpy(&last, &s, sizeof(s));
  status_snapshot.publish(s);
  published = true;
}
