// Phosphor: firmware for the Waveshare ESP32-S3-Touch-LCD-3.49 desk gadget. The core (Wi-Fi portal, HTTP API, OTA) is
// shared code; the hardware is one Board subclass (main/board). Build with BOARD_TOUCH349 defined (build.sh does).
//
// The bar handles its own touch and back buttons (Touch349Board): swipe left/right = page, swipe up/down = volume,
// PWR = screen off/on (hold 3 s: power off on battery), BOOT = brightness (hold 5 s: forget Wi-Fi), RESET = restart.

#include "../src/core/Diag.h"
#include "esp_heap_caps.h"
#include "../src/core/state.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <algorithm>
#include <string>
#include <esp_log.h>
#include <esp_timer.h>
#include "../src/core/Board.h"
#include "../src/core/net.h"
#include "../src/core/Watchdog.h"
#include "device_api.h"
#include "scene_host.h"
#include "../src/core/Improv.h"
#include "../src/ui/runtime/runtime.h"
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <nvs_flash.h>
#ifndef BOARD_TOUCH349
#error "Phosphor only supports the Waveshare ESP32-S3-Touch-LCD-3.49: build with -DBOARD_TOUCH349 (see build.sh)"
#endif
#include "board/Touch349Board.h"

Touch349Board &touch349()
{
  static Touch349Board instance;
  return instance;
}

Board &board() { return touch349(); }

#define SENSOR_INTERVAL_MS 5000

// Seconds between compile and the firmware running on the board (USB upload).
#define UPLOAD_DELAY_S 25

DeviceState state;

static int last_second = -1;
static int64_t last_sensor_ms = 0;
static int64_t last_frame_ms = 0;
static TaskHandle_t loop_task = nullptr;

void IRAM_ATTR Board_WakeLoopFromIsr()
{
  if (!loop_task) return;
  BaseType_t woken = pdFALSE;
  vTaskNotifyGiveFromISR(loop_task, &woken);
  portYIELD_FROM_ISR(woken);
}

void Board_WakeLoop()
{
  if (loop_task) xTaskNotifyGive(loop_task);
}

static const char *BUILD_MONTHS[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

// Seconds since 2000-01-01, only used to compare the board clock with compile time.
static uint32_t toSeconds(const DateTime &t)
{
  static const int days_before[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
  uint32_t days = (t.year - 2000) * 365 + (t.year - 2000 + 3) / 4 + days_before[t.month - 1] + (t.day - 1);
  if (t.month > 2 && (t.year % 4) == 0) {
    days++;
  }
  return ((days * 24 + t.hour) * 60 + t.minute) * 60 + t.second;
}

// Sets the board clock from the compile timestamp when it is behind it. NTP corrects it once online.
static void syncClockFromBuild()
{
  char mon[4] = { 0 };
  DateTime build = {};
  sscanf(__DATE__, "%3s %d %d", mon, &build.day, &build.year);
  sscanf(__TIME__, "%d:%d:%d", &build.hour, &build.minute, &build.second);
  build.month = 1;
  for (int i = 0; i < 12; i++) {
    if (strcmp(mon, BUILD_MONTHS[i]) == 0) {
      build.month = i + 1;
    }
  }

  DateTime now = board().now();
  bool valid = now.year >= 2024 && now.month >= 1 && now.month <= 12 && now.day >= 1;
  if (valid && toSeconds(now) >= toSeconds(build) + UPLOAD_DELAY_S) {
    return;
  }

  build.second += UPLOAD_DELAY_S;
  build.minute += build.second / 60;
  build.second %= 60;
  build.hour += build.minute / 60;
  build.minute %= 60;
  build.hour %= 24;
  board().setTime(build);
  Net_ForgetRtcZone();  // the build time is a guess, the offset it was written under is not known
}

static void readSensors()
{
  Sensors s = board().readSensors();
  if (!isnan(s.temp_c)) {
    state.temp_c = s.temp_c;
    state.humi = s.humidity;
  }
  state.batt_v = s.battery_v;
  state.batt_pct = s.battery_pct;
  state.charging = s.charging;
}

static void setup()
{
  esp_log_level_set("*", ESP_LOG_INFO);  // boot logs only warnings (sdkconfig.defaults)
  Improv_Begin();
  vTaskDelay(pdMS_TO_TICKS(300));
  loop_task = xTaskGetCurrentTaskHandle();

  sceneHostInstall();  // before the board: its gadget starts the scenes
  board().begin();
  syncClockFromBuild();
  readSensors();

  model::nav().home = Page::Clock;
  model::nav().page = Page::Clock;
  state.image = (uint8_t *)heap_caps_calloc(1, board().frameBytes(), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  touch349().showNotice("Phosphor", "Connecting to Wi-Fi...");
  static const NetUi net_ui = {
    [](const char *name) { state.name = name; },
    [](const char *ap_name) { touch349().showSetup(ap_name); },
    [](const char *title, const char *line) { touch349().showNotice(title, line); },
    [] { state.dirty = true; },
  };
  Net_Begin(false, net_ui);
  ESP_LOGI("main", "firmware %s on %s, name %s, last reset: %s", FW_VERSION, board().model(), state.name.c_str(), Watchdog_ResetReason());
  ESP_LOGI("main", "after setup: psram free %u, internal free %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  Watchdog_Begin();  // after Wi-Fi setup, which may wait for someone at the portal
}

static void loop()
{
  diag::loopWake();
  Watchdog_Feed();
  touch349().sleepIfDue();
  Net_Loop();
  DeviceApi_Run();  // what HTTP requests asked of this task (core/DeviceApi.h)

  if (model::nav().until_ms && (esp_timer_get_time() / 1000) - model::nav().until_ms > 0) {
    model::nav().page = model::nav().home;
    model::nav().until_ms = 0;
    state.dirty = true;
  }

  if ((esp_timer_get_time() / 1000) - last_sensor_ms > SENSOR_INTERVAL_MS) {
    readSensors();
    last_sensor_ms = (esp_timer_get_time() / 1000);
  }

  // LVGL (ui/runtime): /cmd touches queued for the loop, a frame that did not reach the panel.
  uint32_t ui_wait = ui::run(esp_timer_get_time() / 1000, touch349().frameIntervalMs());
  if (ui::faulted()) {
    // The display's DMA could not be recovered (hal/display.h): no buffer is safe to touch again.
    ESP_LOGE("main", "display faulted, restarting");
    vTaskDelay(pdMS_TO_TICKS(50));
    esp_restart();
  }

  DateTime now = board().now();
  touch349().tick(now);
  bool ticking = model::nav().page == Page::Clock || model::nav().page == Page::Info;
  uint32_t frame_ms = touch349().frameIntervalMs();
  bool animating = frame_ms && (esp_timer_get_time() / 1000) - last_frame_ms >= frame_ms;
  if (Net_NoticeHeld()) {
    // an update notice stays up (net.cpp); pages render again when it ends
    last_frame_ms = (esp_timer_get_time() / 1000);  // and the loop does not spin for a frame meanwhile
  } else if (state.dirty || animating || (ticking && now.second != last_second)) {
    last_second = now.second;
    last_frame_ms = (esp_timer_get_time() / 1000);
    state.dirty = false;
    diag::renderBegin();
    int64_t t0 = esp_timer_get_time();
    touch349().render(now);
    diag::frameRendered((int)model::nav().page, (uint32_t)(esp_timer_get_time() - t0));
  }
  // Sleep until the board needs polling, the next frame is due, or an interrupt (touch, button) or an HTTP request
  // wakes the loop.
  uint32_t wait = std::min(touch349().idleMs(), ui_wait);
  frame_ms = touch349().frameIntervalMs();
  if (frame_ms) {
    int64_t since = (esp_timer_get_time() / 1000) - last_frame_ms;
    wait = std::min(wait, since >= frame_ms ? 0u : (uint32_t)(frame_ms - since));
  }
  DeviceApi_Publish();  // what /status reports, read beside this loop
  ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(std::max(wait, (uint32_t)1)));
}

// What the Arduino core did before setup(), kept so devices updated from an Arduino build behave the same.
static void systemInit()
{
  // The bootloader has rollback on: an app from an OTA update boots "pending verify" and is undone on the next reset
  // unless it confirms itself. Confirmed at once, as the Arduino core did.
  const esp_partition_t *running = esp_ota_get_running_partition();
  esp_ota_img_states_t ota_state;
  if (esp_ota_get_state_partition(running, &ota_state) == ESP_OK && ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
    // a failure here means the update is rolled back on the next reset: say so in the log
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_ota_mark_app_valid_cancel_rollback());
  }

  // NVS holds Wi-Fi and preferences. Erased only when it cannot be used as it is (full, or a newer format).
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_LOGE("main", "NVS unusable (%s), erasing it", esp_err_to_name(err));
    err = nvs_flash_erase();
    if (err == ESP_OK) {
      err = nvs_flash_init();
    }
  }
  if (err != ESP_OK) {
    ESP_LOGE("main", "NVS init failed: %s", esp_err_to_name(err));
  }
}

// The main task (8 KB stack, core 1, sdkconfig.defaults) runs setup() once, then the loop for good.
extern "C" void app_main()
{
  systemInit();
  setup();
  for (;;) {
    loop();
  }
}
