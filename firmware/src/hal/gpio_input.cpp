#include "gpio_input.h"

#include <esp_err.h>

namespace hal::gpio_input {

void pullup(int pin, gpio_int_type_t edges, gpio_isr_t isr)
{
  gpio_config_t c = {};
  c.pin_bit_mask = 1ULL << pin;
  c.mode = GPIO_MODE_INPUT;
  c.pull_up_en = GPIO_PULLUP_ENABLE;
  c.intr_type = edges;
  ESP_ERROR_CHECK(gpio_config(&c));
  if (isr) {
    static bool service = false;  // installed once; a second install only logs an error
    if (!service) {
      esp_err_t err = gpio_install_isr_service(0);
      if (err != ESP_ERR_INVALID_STATE) ESP_ERROR_CHECK(err);  // INVALID_STATE: someone else installed it already
      service = true;
    }
    ESP_ERROR_CHECK(gpio_isr_handler_add((gpio_num_t)pin, isr, nullptr));
  }
}

}  // namespace hal::gpio_input
