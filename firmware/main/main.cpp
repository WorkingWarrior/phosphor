// Phosphor: firmware for the Waveshare ESP32-S3-Touch-LCD-3.49 desk gadget. The core (Wi-Fi portal, HTTP API, OTA) is
// shared code; the hardware is one Board subclass (src/boards/touch349). Build with BOARD_TOUCH349 defined (build.sh does).
//
// The bar handles its own touch and back buttons (Touch349Board): swipe left/right = page, swipe up/down = volume,
// PWR = screen off/on (hold 3 s: power off on battery), BOOT = brightness (hold 5 s: forget Wi-Fi), RESET = restart.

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
#include "../src/core/Audio.h"
#include "../src/core/Watchdog.h"
#include "../src/core/HttpServer.h"
#include "../src/core/Prefs.h"
#include "../src/core/Improv.h"
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <nvs_flash.h>
#ifndef BOARD_TOUCH349
#error "Phosphor only supports the Waveshare ESP32-S3-Touch-LCD-3.49: build with -DBOARD_TOUCH349 (see build.sh)"
#endif
#include "../src/boards/touch349/Touch349Board.h"

Board &board()
{
  static Touch349Board instance;
  return instance;
}

#define SENSOR_INTERVAL_MS 5000
#define LONG_PRESS_MS 5000
#define VOLUME_HOLD_MS 1000
#define DOUBLE_TAP_MS 400

// Seconds between compile and the sketch running on the board (USB upload).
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

static const int VOLUME_STEPS[] = { 25, 45, 65, 85, 100 };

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

static void onShortPress()
{
  state.mode = state.mode == Mode::Clock ? Mode::Info : state.home;
  state.mode_until_ms = 0;
  state.dirty = true;
}

// A short message page that goes back by itself, for button feedback.
static void showBrief(const char *title, const std::string &text)
{
  state.message_title = title;
  state.message = text;
  state.mode = Mode::Message;
  state.mode_until_ms = (esp_timer_get_time() / 1000) + 1500;
  state.dirty = true;
}

// Next volume step, wrapping round to the quietest; a beep at the new level so it can be heard.
static void stepVolume()
{
  int next = VOLUME_STEPS[0];
  for (int v : VOLUME_STEPS) {
    if (v > Audio_Volume()) {
      next = v;
      break;
    }
  }
  Audio_SetVolume(next, true);
  Audio_Beep(880, 150);
  showBrief("Volume", "%" + std::to_string(next));
}

static void applyTheme(bool inverted)
{
  state.inverted = inverted;
  board().setInverted(inverted);
}

static void toggleTheme()
{
  applyTheme(!state.inverted);
  Prefs prefs;
  prefs.begin("rlcd", false);
  prefs.putBool("inverted", state.inverted);
  prefs.end();
}

// KEY gestures are told apart on release: a tap waits DOUBLE_TAP_MS for a second one (only on boards with a theme
// to switch, so elsewhere a tap acts at once).
static void handleKey()
{
  static int64_t down_ms = 0, tap_ms = 0;
  static bool long_done = false;
  bool down = board().keyDown();
  int64_t now = (esp_timer_get_time() / 1000);
  if (down && !down_ms) {
    down_ms = now;
    long_done = false;
  }
  if (down && !long_done && now - down_ms > LONG_PRESS_MS) {
    long_done = true;
    board().showNotice("Resetting Wi-Fi", "Setup network will open");
    vTaskDelay(pdMS_TO_TICKS(1500));
    Net_ResetWifi();
  }
  if (!down && down_ms) {
    int64_t held = now - down_ms;
    down_ms = 0;
    if (long_done || held <= 30) {
      // Wi-Fi reset already handled, or contact bounce
    } else if (held >= VOLUME_HOLD_MS) {
      tap_ms = 0;
      if (Audio_Ready()) {
        stepVolume();
      }
    } else if (tap_ms) {
      tap_ms = 0;
      toggleTheme();
    } else if (board().canInvert()) {
      tap_ms = now;
    } else {
      onShortPress();
    }
  }
  if (tap_ms && !down && now - tap_ms >= DOUBLE_TAP_MS) {
    tap_ms = 0;
    onShortPress();
  }
}

static void audioInitTask(void *)
{
  ESP_LOGI("audio", "starting");
  bool ok = Audio_Begin();
  ESP_LOG_LEVEL_LOCAL(ok ? ESP_LOG_INFO : ESP_LOG_WARN, "audio", "%s", ok ? "ready" : "unavailable");
  vTaskDelete(nullptr);
}

static void setup()
{
  esp_log_level_set("*", ESP_LOG_INFO);  // boot logs only warnings (sdkconfig.defaults)
  Improv_Begin();
  vTaskDelay(pdMS_TO_TICKS(300));
  loop_task = xTaskGetCurrentTaskHandle();

  board().begin();
  Prefs prefs;
  prefs.begin("rlcd", true);
  applyTheme(prefs.getBool("inverted", false));
  prefs.end();
  syncClockFromBuild();
  readSensors();

  board().showNotice("Phosphor", "Connecting to Wi-Fi...");
  Net_Begin(false);
  // Audio starts in its own task: if a codec ever hangs, the screen, HTTP API and OTA keep working.
  xTaskCreatePinnedToCore(audioInitTask, "audio_init", 6144, nullptr, 3, nullptr, 0);
  ESP_LOGI("main", "firmware %s on %s, name %s, last reset: %s", FW_VERSION, board().model(), state.name.c_str(), Watchdog_ResetReason());
  Watchdog_Begin();  // after Wi-Fi setup, which may wait for someone at the portal
}

static void loop()
{
  http::lock();  // HTTP requests run in the server's task, only while the loop sleeps
  Watchdog_Feed();
  board().sleepIfDue();
  Net_Loop();
  handleKey();

  if (state.mode_until_ms && (esp_timer_get_time() / 1000) - state.mode_until_ms > 0) {
    state.mode = state.home;
    state.mode_until_ms = 0;
    state.dirty = true;
  }

  if ((esp_timer_get_time() / 1000) - last_sensor_ms > SENSOR_INTERVAL_MS) {
    readSensors();
    last_sensor_ms = (esp_timer_get_time() / 1000);
  }

  DateTime now = board().now();
  board().tick(now);
  bool ticking = state.mode == Mode::Clock || state.mode == Mode::Info;
  uint32_t frame_ms = board().frameIntervalMs();
  bool animating = frame_ms && (esp_timer_get_time() / 1000) - last_frame_ms >= frame_ms;
  if (state.dirty || animating || (ticking && now.second != last_second)) {
    last_second = now.second;
    last_frame_ms = (esp_timer_get_time() / 1000);
    state.dirty = false;
    board().render(now);
  }
  // Sleep until the board needs polling, the next frame is due, or an interrupt (touch, button) or an HTTP request
  // wakes the loop.
  uint32_t wait = board().idleMs();
  frame_ms = board().frameIntervalMs();
  if (frame_ms) {
    int64_t since = (esp_timer_get_time() / 1000) - last_frame_ms;
    wait = std::min(wait, since >= frame_ms ? 0u : (uint32_t)(frame_ms - since));
  }
  http::unlock();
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
    esp_ota_mark_app_valid_cancel_rollback();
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
