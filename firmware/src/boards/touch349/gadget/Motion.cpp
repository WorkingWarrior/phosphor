#ifdef BOARD_TOUCH349

#include "Motion.h"
#include <math.h>
#include <esp_log.h>
#include <algorithm>
#include <esp_timer.h>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "../../../core/Snapshot.h"
#include "../../../core/PortLocks.h"

#define QMI_ADDR 0x6b
#define REG_WHO_AM_I 0x00  // 0x05
#define REG_CTRL1 0x02
#define REG_CTRL2 0x03  // accel: full scale + output rate
#define REG_CTRL5 0x06  // low pass filter
#define REG_CTRL7 0x08  // sensor enable
#define REG_CTRL8 0x09  // motion engines, and which pin they use
#define REG_CTRL9 0x0A  // host commands
#define REG_CAL1_L 0x0B  // CAL1_L .. CAL4_H: command parameters
#define REG_STATUSINT 0x2D
#define REG_STATUS1 0x2F
#define STATUS1_ANY_MOTION 0x20  // seen on this board: set while it moves, clear when still
#define CMD_ACK 0x00
#define CMD_CONFIGURE_MOTION 0x0E
#define REG_AX_L 0x35
#define REG_RESET 0x60

// Sampling: a small task (core 0) reads the accelerometer every 2 ms (on pages that take knocks; slower or not at all on
// the others, see want()) while the chip makes a new sample every 1 ms (1 kHz,
// no low pass: CTRL5 stays 0). The old way read it from the main loop every 15 ms or more at ~235 Hz and compared two
// consecutive samples, so a desk knock (a burst a few ms long) was usually missed between two reads. Now the task tracks
// how far the magnitude jumps off a slow baseline and keeps the peak, so it sees the spike however short it is. The
// hardware tap engine was not used: it needs a CTRL9 command sequence and tuned thresholds, reports on an interrupt line
// only the V2 board wires (through the TCA9554 to GPIO8), and is made for the device being tapped, not for a table.
static I2cMasterBus *bus = nullptr;
static i2c_master_dev_handle_t dev = nullptr;
static bool ok = false;
// What the sample task measured (F-03): published as one snapshot after every read, so gravity, raw and shake always
// come from the same sample. Knocks are counted, not flagged: a reader compares counts, nothing is cleared across tasks.
struct MotionState {
  float raw[3] = { 0, 0, 1 }, grav[3] = { 0, 0, 1 };
  float shake = 0;
  uint32_t reads_sec = 0, reads_rate = 0;  // reads per second, for /status
  float peak_bucket[4] = { 0, 0, 0, 0 };   // peak of the last ~4 s in 1 s buckets (for /status)
  uint32_t peak_sec[4] = { 0, 0, 0, 0 };
};
static MotionState ms_w;  // sample task only
static MuxSnapshot<MotionState, PortMuxLock> ms;
static std::atomic<uint32_t> knock_count{ 0 };
static uint32_t knock_taken = 0;       // UI task only (Motion_TakeKnock)
static int64_t knock_quiet_until = 0;  // sample task only

// The rate follows what the pages ask for: a page that takes knocks gets 2 ms reads, one that only reads gravity or
// shake gets 20 ms, and with nobody asking for a second the task sleeps until the next call (no I2C traffic at all).
// With the motion interrupt (V2, Motion_UseWakeInterrupt) a tilt page is read only while the board moves: the chip's
// any-motion engine raises INT1, which reaches GPIO8 through the TCA9554, and the reads go on for MOVE_HOLD_MS after
// the last motion (and as long after the page starts asking, so gravity settles).
static const uint32_t WANT_HOLD_MS = 1000, MOVE_HOLD_MS = 1500;
static const TickType_t KNOCK_TICKS = 2, TILT_TICKS = 20;
static TaskHandle_t task = nullptr;
static std::atomic<int64_t> want_knock_ms{ 0 }, want_tilt_ms{ 0 };  // 64-bit: atomic, set by the UI task
static uint32_t reads_n = 0;  // sample task only
static bool wake_irq = false;
static std::atomic<bool> edge{ false };  // set by the GPIO8 ISR (32-bit atomic: allowed there)
static std::atomic<int64_t> moving_until{ 0 };

static bool wanted(int64_t when, int64_t now) { return now - when < WANT_HOLD_MS; }

static void want(std::atomic<int64_t> &when)
{
  int64_t now = (esp_timer_get_time() / 1000);
  bool was = wanted(when, now);
  when = now;
  if (!was && task) {
    moving_until = now + MOVE_HOLD_MS;
    xTaskNotifyGive(task);
  }
}

// A knock: the magnitude jumps this far off its baseline (g). Noise at 1 kHz is about 0.005 g, a speaker beep about 0.03 g.
static const float KNOCK_G = 0.12f;

static bool writeReg(uint8_t reg, uint8_t val) { return bus->i2c_write_buff(dev, reg, &val, 1) == ESP_OK; }

// Sensor reading (it points up, against gravity) into the down direction in screen axes (x right, y down, z out of
// the glass). Standing on the desk the board reads (0, -0.75, 0.62): sensor y runs down the screen, z out of the glass,
// so for a right-handed sensor x runs to the left.
static void toScreen(const float *s, float *o)
{
  o[0] = s[0];
  o[1] = -s[1];
  o[2] = -s[2];
}

static void sampleTask(void *)
{
  float g[3] = { 0, 0, 1 }, base = 1, sh = 0;
  int64_t last = (esp_timer_get_time() / 1000);
  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    int64_t t = (esp_timer_get_time() / 1000);
    bool tilt = wanted(want_tilt_ms, t);
    if (edge.exchange(false, std::memory_order_acquire)) {  // an expander interrupt: any-motion, or another input (touch) that shares the line
      uint8_t s1 = 0;
      if (tilt && bus->i2c_read_buff(dev, REG_STATUS1, &s1, 1) == ESP_OK && (s1 & STATUS1_ANY_MOTION)) {
        moving_until = t + MOVE_HOLD_MS;
      }
    }
    if (wanted(want_knock_ms, t)) {
      vTaskDelayUntil(&wake, KNOCK_TICKS);
    } else if (tilt && (!wake_irq || (moving_until - t) > 0)) {
      vTaskDelayUntil(&wake, TILT_TICKS);
    } else {
      ulTaskNotifyTake(pdTRUE, tilt ? pdMS_TO_TICKS(WANT_HOLD_MS) : portMAX_DELAY);  // a still tilt page: wake to see it go
      wake = xTaskGetTickCount();  // or vTaskDelayUntil would run the missed periods back to back
      last = (esp_timer_get_time() / 1000);  // the filters see one short step, not the whole sleep
      continue;                    // decide again: the wake may have been for nothing to read
    }
    uint8_t b[6];
    if (bus->i2c_read_buff(dev, REG_AX_L, b, 6) != ESP_OK) continue;
    int64_t now = (esp_timer_get_time() / 1000);
    uint32_t sec = (uint32_t)(now / 1000);
    if (sec != ms_w.reads_sec) {
      ms_w.reads_rate = sec == ms_w.reads_sec + 1 ? reads_n : 0;
      ms_w.reads_sec = sec;
      reads_n = 0;
    }
    reads_n++;
    float dt = std::min(0.05f, std::max(0.001f, (float)(now - last) / 1000.0f));
    last = now;
    float s[3];
    for (int i = 0; i < 3; i++) s[i] = (int16_t)(b[2 * i] | (b[2 * i + 1] << 8)) / 16384.0f;
    float a[3];
    toScreen(s, a);
    for (int i = 0; i < 3; i++) ms_w.raw[i] = s[i];

    float k = 1 - expf(-dt / 0.12f);  // gravity: low pass, ~120 ms
    for (int i = 0; i < 3; i++) {
      g[i] += (a[i] - g[i]) * k;
      ms_w.grav[i] = g[i];
    }
    float mag = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    float kb = 1 - expf(-dt / 0.04f);  // baseline of the magnitude: follows tilt and slow moves, not a spike
    float dev = fabsf(mag - base);
    base += (mag - base) * kb;
    float dev_g = fabsf(mag - 1);
    sh = std::max(sh * expf(-dt / 0.35f), std::clamp((dev_g - 0.35f) / 0.9f, 0.0f, 1.0f));
    ms_w.shake = sh;

    int bi = sec & 3;
    if (ms_w.peak_sec[bi] != sec) {
      ms_w.peak_sec[bi] = sec;
      ms_w.peak_bucket[bi] = 0;
    }
    if (dev > ms_w.peak_bucket[bi]) ms_w.peak_bucket[bi] = dev;
    ms.publish(ms_w);

    if (dev > KNOCK_G && sh < 0.3f && (now - knock_quiet_until) > 0) {
      knock_count.fetch_add(1, std::memory_order_release);
      knock_quiet_until = now + 120;  // short enough for a quick double knock (21: two knocks = hit), longer than the ring
    }
  }
}

bool Motion_Begin(I2cMasterBus *b)
{
  bus = b;
  i2c_device_config_t cfg = {};
  cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  cfg.device_address = QMI_ADDR;
  cfg.scl_speed_hz = 300000;
  if (i2c_master_bus_add_device(bus->Get_I2cBusHandle(), &cfg, &dev) != ESP_OK) return false;
  uint8_t id = 0;
  if (bus->i2c_read_buff(dev, REG_WHO_AM_I, &id, 1) != ESP_OK || id != 0x05) {
    ESP_LOGW("motion", "no QMI8658 (id %02x)", id);
    return false;
  }
  writeReg(REG_RESET, 0xB0);
  vTaskDelay(pdMS_TO_TICKS(15));
  ok = writeReg(REG_CTRL1, 0x40)     // register address auto increment
       && writeReg(REG_CTRL2, 0x03)  // +-2 g, 1 kHz
       && writeReg(REG_CTRL5, 0x00)  // no low pass filter
       && writeReg(REG_CTRL7, 0x01); // accelerometer on
  ESP_LOG_LEVEL_LOCAL(ok ? ESP_LOG_INFO : ESP_LOG_ERROR, "motion", "QMI8658 %s", ok ? "on" : "failed");
  if (ok) xTaskCreatePinnedToCore(sampleTask, "motion", 4096, nullptr, 2, &task, 0);
  return ok;
}

bool Motion_Ok() { return ok; }

// A CTRL9 command: write it, wait for the done flag (STATUSINT bit 7), acknowledge, wait for the flag to clear.
static bool command(uint8_t cmd)
{
  if (!writeReg(REG_CTRL9, cmd)) return false;
  for (int pass = 0; pass < 2; pass++) {
    int64_t t0 = (esp_timer_get_time() / 1000);
    for (;;) {
      uint8_t v = 0;
      if (bus->i2c_read_buff(dev, REG_STATUSINT, &v, 1) == ESP_OK && ((v & 0x80) != 0) == (pass == 0)) break;
      if ((esp_timer_get_time() / 1000) - t0 > 500) return false;
      vTaskDelay(pdMS_TO_TICKS(1));
    }
    if (pass == 0 && !writeReg(REG_CTRL9, CMD_ACK)) return false;
  }
  return true;
}

// Any-motion on INT1, data-ready off. Thresholds and window as found on the board: CAL bytes 2 (x, y, z) and a window of
// 4 samples stay quiet on a still desk and fire on a gentle tilt. Called once the board has the GPIO8 interrupt.
bool Motion_UseWakeInterrupt()
{
  if (!ok) return false;
  bool done = writeReg(REG_CTRL7, 0x00)  // accelerometer off while the engine is set up
              && writeReg(REG_CAL1_L, 2) && writeReg(REG_CAL1_L + 1, 2) && writeReg(REG_CAL1_L + 2, 2)  // any-motion x, y, z
              && writeReg(REG_CAL1_L + 3, 0) && writeReg(REG_CAL1_L + 4, 0) && writeReg(REG_CAL1_L + 5, 0)  // no-motion
              && writeReg(REG_CAL1_L + 6, 0x07)  // any-motion on x, y, z, either one
              && writeReg(REG_CAL1_L + 7, 0x01) && command(CMD_CONFIGURE_MOTION)  // first page of the parameters
              && writeReg(REG_CAL1_L, 4) && writeReg(REG_CAL1_L + 1, 0) && writeReg(REG_CAL1_L + 2, 0)  // window: 4 samples
              && writeReg(REG_CAL1_L + 3, 0) && writeReg(REG_CAL1_L + 4, 0) && writeReg(REG_CAL1_L + 5, 0)
              && writeReg(REG_CAL1_L + 7, 0x02) && command(CMD_CONFIGURE_MOTION)  // second page
              && writeReg(REG_CTRL1, 0x48)  // address auto increment, INT1 output on
              && writeReg(REG_CTRL8, 0x42);  // motion events on INT1, any-motion on
  done = writeReg(REG_CTRL7, 0x21) && done;  // accelerometer on, data-ready interrupt off (it would pulse INT2 at 1 kHz)
  wake_irq = done;
  ESP_LOG_LEVEL_LOCAL(done ? ESP_LOG_INFO : ESP_LOG_WARN, "motion", "wake interrupt %s", done ? "on" : "failed");
  return done;
}

void Motion_Sleep(bool asleep)
{
  if (ok) writeReg(REG_CTRL7, asleep ? 0x00 : wake_irq ? 0x21 : 0x01);
}

// From the GPIO8 interrupt: something on the expander changed, maybe the motion engine.
void IRAM_ATTR Motion_ExpanderEdge()
{
  if (!wake_irq || !task) return;
  edge.store(true, std::memory_order_release);
  BaseType_t woken = pdFALSE;
  vTaskNotifyGiveFromISR(task, &woken);
  if (woken) portYIELD_FROM_ISR();
}

// Sampling runs in its own task (sampleTask); nothing to do from the main loop.
void Motion_Update() {}

void Motion_Gravity(float &x, float &y, float &z)
{
  want(want_tilt_ms);
  MotionState m = ms.read();
  x = m.grav[0];
  y = m.grav[1];
  z = m.grav[2];
}

void Motion_Raw(float &x, float &y, float &z)
{
  MotionState m = ms.read();
  x = m.raw[0];
  y = m.raw[1];
  z = m.raw[2];
}

float Motion_Shake()
{
  want(want_tilt_ms);
  return ms.read().shake;
}

// True once for any number of knocks since the last call (as the flag did), without clearing anything the sample
// task writes: a knock counted while this runs is reported by the next call.
bool Motion_TakeKnock()
{
  want(want_knock_ms);
  uint32_t c = knock_count.load(std::memory_order_acquire);
  bool k = c != knock_taken;
  knock_taken = c;
  return k;
}

uint32_t Motion_KnockCount() { return knock_count.load(std::memory_order_relaxed); }

uint32_t Motion_ReadRate()
{
  MotionState m = ms.read();
  return (uint32_t)(esp_timer_get_time() / 1000000) - m.reads_sec <= 1 ? m.reads_rate : 0;
}

float Motion_KnockPeak()
{
  MotionState m = ms.read();
  uint32_t sec = (uint32_t)(esp_timer_get_time() / 1000000);
  float p = 0;
  for (int i = 0; i < 4; i++)
    if (sec - m.peak_sec[i] < 4 && m.peak_bucket[i] > p) p = m.peak_bucket[i];
  return p;
}

#endif
