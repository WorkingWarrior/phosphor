#pragma once
// An input pin with the pull-up and, with an isr, an interrupt on the given edges (the GPIO ISR service is installed
// once). Shared by hal/buttons and the board's expander interrupt line.
#include <driver/gpio.h>

namespace hal::gpio_input {

void pullup(int pin, gpio_int_type_t edges = GPIO_INTR_DISABLE, gpio_isr_t isr = nullptr);
inline bool low(int pin) { return gpio_get_level((gpio_num_t)pin) == 0; }

}  // namespace hal::gpio_input
