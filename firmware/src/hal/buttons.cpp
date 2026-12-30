#include "buttons.h"

#include "gpio_input.h"
#include <driver/gpio.h>
#include <esp_attr.h>

namespace hal::buttons {

namespace {
void (*edge_)() = nullptr;
void IRAM_ATTR isr(void *)
{
  if (edge_) edge_();
}
}  // namespace

void begin(void (*on_edge)())
{
  edge_ = on_edge;
  gpio_input::pullup(BOOT_PIN, GPIO_INTR_ANYEDGE, isr);
  gpio_input::pullup(PWR_PIN, GPIO_INTR_ANYEDGE, isr);
}

bool pwr() { return gpio_get_level((gpio_num_t)PWR_PIN) == 0; }
bool boot() { return gpio_get_level((gpio_num_t)BOOT_PIN) == 0; }

}  // namespace hal::buttons
