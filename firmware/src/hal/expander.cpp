#include "expander.h"

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <esp_log.h>

namespace hal::expander {

namespace {
constexpr uint16_t ADDR = 0x20;
constexpr int REG_INPUT = 0x00;
constexpr int REG_OUTPUT = 0x01;
constexpr int REG_CONFIG = 0x03;
I2cMasterBus *bus_ = nullptr;
i2c_master_dev_handle_t dev_ = nullptr;
SemaphoreHandle_t mx_ = nullptr;
}  // namespace

bool begin(I2cMasterBus *bus)
{
  i2c_device_config_t cfg = {};
  cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  cfg.device_address = ADDR;
  cfg.scl_speed_hz = 300000;
  if (i2c_master_bus_add_device(bus->Get_I2cBusHandle(), &cfg, &dev_) != ESP_OK) {
    ESP_LOGE("expander", "TCA9554 not found");
    dev_ = nullptr;
    return false;
  }
  bus_ = bus;
  mx_ = xSemaphoreCreateMutex();
  setPowerLatch(true);  // level first, then make it an output
  setOutput(EXIO_AMP, false);
  uint8_t config = 0xff;
  bus_->i2c_read_buff(dev_, REG_CONFIG, &config, 1);
  config &= ~((1 << EXIO_BATTERY_LATCH) | (1 << EXIO_AMP));
  bus_->i2c_write_buff(dev_, REG_CONFIG, &config, 1);
  return true;
}

bool present() { return dev_ != nullptr; }

void setOutput(int bit, bool on)
{
  if (!dev_) return;
  if (mx_) xSemaphoreTake(mx_, portMAX_DELAY);
  uint8_t value = 0xff;
  bus_->i2c_read_buff(dev_, REG_OUTPUT, &value, 1);
  if (on) {
    value |= 1 << bit;
  } else {
    value &= ~(1 << bit);
  }
  bus_->i2c_write_buff(dev_, REG_OUTPUT, &value, 1);
  if (mx_) xSemaphoreGive(mx_);
}

void makeOutput(int bit)
{
  if (!dev_) return;
  uint8_t config = 0xff;
  bus_->i2c_read_buff(dev_, REG_CONFIG, &config, 1);
  config &= ~(1 << bit);
  bus_->i2c_write_buff(dev_, REG_CONFIG, &config, 1);
}

void clearIrq()
{
  if (!dev_) return;
  lock();
  clearIrqLocked();
  unlock();
}

void lock()
{
  if (mx_) xSemaphoreTake(mx_, portMAX_DELAY);
}

void unlock()
{
  if (mx_) xSemaphoreGive(mx_);
}

bool clearIrqLocked()
{
  if (!dev_) return false;
  uint8_t in;
  return bus_->i2c_read_buff(dev_, REG_INPUT, &in, 1) == ESP_OK;
}

}  // namespace hal::expander
