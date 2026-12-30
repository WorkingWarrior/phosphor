#pragma once
// The PWR (GPIO16) and BOOT (GPIO0) keys on the back of the Waveshare ESP32-S3-Touch-LCD-3.49, both low while pressed.
// What a tap or a hold means is app/buttons.h; this only reads them and wakes the main loop on a change.
// Contract: architecture/gui-lvgl/02-target-architecture.md section 4.1 (hal/buttons).
namespace hal::buttons {

constexpr int BOOT_PIN = 0;
constexpr int PWR_PIN = 16;  // the PWR key (Waveshare demo 07_BATT_PWR_Test)

// Inputs with pull-ups; on_edge runs in interrupt context on either edge of either key.
void begin(void (*on_edge)());
bool pwr();
bool boot();

}  // namespace hal::buttons
