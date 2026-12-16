#pragma once

// Pins and expander bits of the 3.49 bar that both the board code (Touch349Board.cpp) and its power manager
// (Touch349Power.cpp) use.

#include <driver/gpio.h>

#define V1_LCD_BL_PIN 8
#define V2_LCD_BL_PIN 42

#define BOOT_PIN 0
#define PWR_PIN 16  // the PWR key, low while pressed (Waveshare demo 07_BATT_PWR_Test)

// TCA9554 registers and the pin that holds the battery power switch closed.
#define TCA_REG_INPUT 0x00
#define TCA_REG_OUTPUT 0x01
#define TCA_REG_CONFIG 0x03
#define TCA_EXIO_V2_BL_EN 1
#define TCA_EXIO_BATTERY_LATCH 6
#define TCA_EXIO_AMP 7  // speaker amplifier enable
// V2: the TCA9554 interrupt output (any input that changes: TP_INT on EXIO0, the IMU on EXIO2/3, the RTC on EXIO4).
#define V2_EXIO_INT_PIN 8

// Night sleep (V2, on battery unless the settings allow USB too): after settings::sleepAfterS() without a touch or a
// button the screen goes dark, Wi-Fi goes off and the chip sleeps in steps of NIGHT_STEP_S, checking between them
// whether the night, or the sleep, is over.
#define NIGHT_STEP_S 30

inline bool pinLow(int pin) { return gpio_get_level((gpio_num_t)pin) == 0; }
