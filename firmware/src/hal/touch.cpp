#include "touch.h"

#include <algorithm>
#include <atomic>

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"

namespace hal::touch {

namespace {

constexpr uint8_t ADDR = 0x3b;
// The same bounds as hal/i2c_bsp (I2cMasterBus), which read the controller before.
constexpr int BUS_IDLE_TIMEOUT_MS = 1000, TRANSFER_TIMEOUT_MS = 5000;
constexpr int NATIVE_W = H;  // the native panel is portrait, 172 wide

i2c_master_bus_handle_t bus_ = nullptr;
i2c_master_dev_handle_t dev_ = nullptr;
int irq_pin_ = -1;
void (*release_latch_)() = nullptr;
std::atomic<uint32_t> edges_{ 0 };  // written by the interrupt, read by the loop
uint32_t edges_seen_ = 0;

bool lineLow() { return irq_pin_ >= 0 && gpio_get_level((gpio_num_t)irq_pin_) == 0; }

}  // namespace

esp_err_t begin(i2c_master_bus_handle_t bus)
{
  bus_ = bus;
  i2c_device_config_t cfg = {};
  cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  cfg.device_address = ADDR;
  cfg.scl_speed_hz = 300000;
  esp_err_t err = i2c_master_bus_add_device(bus, &cfg, &dev_);
  if (err != ESP_OK) {
    dev_ = nullptr;
    ESP_LOGE("touch349", "touch controller not found");
  }
  return err;
}

void useIrq(int irq_pin, void (*release_latch)())
{
  release_latch_ = release_latch;
  irq_pin_ = irq_pin;
}

void IRAM_ATTR edgeFromIsr() { edges_.fetch_add(1, std::memory_order_relaxed); }

bool wanted(bool held)
{
  if (irq_pin_ < 0 || held) return true;
  uint32_t n = edges_.load(std::memory_order_relaxed);
  bool fresh = n != edges_seen_;
  edges_seen_ = n;
  if (lineLow() && release_latch_) {
    release_latch_();
    return true;
  }
  return fresh;
}

bool active(bool held)
{
  return irq_pin_ < 0 || held || edges_.load(std::memory_order_relaxed) != edges_seen_ || lineLow();
}

bool read(int &x, int &y)
{
  if (!dev_) return false;
  uint8_t cmd[11] = { 0xb5, 0xab, 0xa5, 0x5a, 0x00, 0x00, 0x00, 0x0e, 0x00, 0x00, 0x00 };
  uint8_t buf[32] = { 0 };
  // Earlier transfers on the bus finish first (as hal/i2c_bsp's i2c_master_write_read_dev).
  if (i2c_master_bus_wait_all_done(bus_, BUS_IDLE_TIMEOUT_MS) != ESP_OK) return false;
  if (i2c_master_transmit_receive(dev_, cmd, sizeof(cmd), buf, sizeof(buf), TRANSFER_TIMEOUT_MS) != ESP_OK) return false;
  if (!(buf[1] > 0 && buf[1] < 5)) return false;  // number of touch points
  // The controller reports along the long edge first (0..639), then the short one (0..171), both mirrored against
  // the landscape strip (the same mapping as Waveshare's own demo, whose rotation matches the display's).
  int along = ((buf[2] & 0x0f) << 8) | buf[3];
  int across = ((buf[4] & 0x0f) << 8) | buf[5];
  x = std::clamp(W - 1 - along, 0, W - 1);
  y = std::clamp(NATIVE_W - 1 - across, 0, H - 1);
  return true;
}

}  // namespace hal::touch
