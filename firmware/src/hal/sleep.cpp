#include "sleep.h"

#include "buttons.h"
#include "expander.h"
#include <driver/gpio.h>
#include <esp_sleep.h>

namespace hal::sleep {

namespace {
constexpr gpio_num_t INT = (gpio_num_t)expander::V2_INT_PIN;
constexpr gpio_num_t PINS[] = { INT, (gpio_num_t)buttons::BOOT_PIN, (gpio_num_t)buttons::PWR_PIN };
}  // namespace

esp_err_t begin()
{
  for (gpio_num_t p : PINS) gpio_intr_disable(p);
  esp_err_t err = gpio_wakeup_enable((gpio_num_t)buttons::BOOT_PIN, GPIO_INTR_LOW_LEVEL);
  if (err == ESP_OK) err = gpio_wakeup_enable((gpio_num_t)buttons::PWR_PIN, GPIO_INTR_LOW_LEVEL);
  if (err == ESP_OK) err = esp_sleep_enable_gpio_wakeup();
  return err;
}

bool armExpander(bool use)
{
  if (!use || gpio_wakeup_enable(INT, GPIO_INTR_LOW_LEVEL) != ESP_OK) {
    gpio_wakeup_disable(INT);
    return false;
  }
  return true;
}

esp_err_t step(uint32_t seconds, int &stage)
{
  stage = 3;
  esp_err_t err = esp_sleep_enable_timer_wakeup((uint64_t)seconds * 1000000ULL);
  if (err == ESP_OK) {
    stage = 2;
    err = esp_light_sleep_start();
  }
  return err;
}

bool wokeByLine() { return esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_GPIO); }

void end()
{
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);  // ESP_ERR_INVALID_STATE when none was set: expected
  for (gpio_num_t p : PINS) gpio_wakeup_disable(p);
  ESP_ERROR_CHECK_WITHOUT_ABORT(gpio_set_intr_type(INT, GPIO_INTR_NEGEDGE));
  ESP_ERROR_CHECK_WITHOUT_ABORT(gpio_set_intr_type((gpio_num_t)buttons::BOOT_PIN, GPIO_INTR_ANYEDGE));
  ESP_ERROR_CHECK_WITHOUT_ABORT(gpio_set_intr_type((gpio_num_t)buttons::PWR_PIN, GPIO_INTR_ANYEDGE));
  for (gpio_num_t p : PINS) ESP_ERROR_CHECK_WITHOUT_ABORT(gpio_intr_enable(p));
}

}  // namespace hal::sleep
