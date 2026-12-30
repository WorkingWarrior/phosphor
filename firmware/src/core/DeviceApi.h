#pragma once

// How the HTTP layer reaches the device (architecture/gui-lvgl/02-target-architecture.md 4.4, 4.5). Every method runs
// in the calling (HTTP) task and returns within a bound: what the UI task owns (pages, LVGL, the gadget state, the
// settings) is reached through its command queue, and a command that is not taken in time answers Busy (HTTP 503)
// without leaving anything half done. Implemented in the composition root, firmware/main/device_api.cpp.

#include <stdint.h>
#include <string>

enum class ApiResult : uint8_t { Ok, Invalid, Busy, Unsupported };  // Busy -> 503, Unsupported -> 501

// Page ids of /status and POST /page: the order of model::Page (the composition root asserts that they match).
constexpr int DEVICE_PAGE_COUNT = 20;

// What /status reports of the UI task's state, published by that task (no round trip).
struct DeviceStatus {
  char name[32];
  int mode;
  float temp_c, humidity, battery_v;
  int volume;  // -1: no speaker (yet)
  int display, brightness, dim;
};

struct DeviceApi {
  virtual DeviceStatus status() = 0;
  // More members for the /status JSON, each with its leading comma (atomics only: the motion counters).
  virtual std::string statusExtra() = 0;
  virtual ApiResult command(const std::string &name, const std::string &arg, std::string &reply) = 0;  // POST /cmd
  virtual ApiResult showPage(int mode) = 0;  // POST /page, a page id; -1 = the home page (POST /clock)
  virtual ApiResult showMessage(std::string text, std::string title, uint32_t ttl_s) = 0;
  // POST /image: the buffer the request may fill (hal::board::FRAME_BYTES long), nullptr while none is free;
  // showImage hands it over (the one it replaces becomes the next free one). On Busy the buffer stays the caller's.
  virtual uint8_t *imageBuffer() = 0;
  virtual ApiResult showImage(uint8_t *buffer, uint32_t ttl_s) = 0;
  // GET /screen into out (hal::board::FRAME_BYTES long): Invalid before the first frame (404).
  virtual ApiResult snapshot(uint8_t *out) = 0;
  // /brightness, /display: set (pct or on >= 0) and/or read into now. Unsupported without the control.
  virtual ApiResult brightness(int pct, int &now) = 0;
  virtual ApiResult display(int on, int &now) = 0;
  virtual ApiResult beep(int volume, int hz, int ms) = 0;
  virtual const char *settingsPage() = 0;  // GET /settings, a constant
  virtual ApiResult settingsText(std::string &out) = 0;
  virtual ApiResult applySettings(const std::string &body, std::string &err) = 0;  // Invalid: err says why
  // Around an asset pack upload: release before the pack is unmapped (Busy: it must not be), restore when it was not
  // replaced. redraw: the page again after a failed upload.
  virtual ApiResult releaseAssets() = 0;
  virtual void restoreAssets() = 0;
  virtual void redraw() = 0;
};

DeviceApi &deviceApi();  // defined in firmware/main/device_api.cpp
