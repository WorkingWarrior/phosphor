#pragma once
// Light sleep of the Waveshare ESP32-S3-Touch-LCD-3.49 over its wake lines: PWR, BOOT and (V2) the expander's interrupt
// output, all low while asserted. The night sleep's policy and its loop are app/power; this only arms and restores the
// lines and enters one step. Main loop only. Contract: architecture/gui-lvgl/02-target-architecture.md section 4.1.
#include <esp_err.h>
#include <stdint.h>

namespace hal::sleep {

// The three lines' edge interrupts off (they would wake the loop, not the chip), PWR and BOOT armed as low-level
// wake-ups. Not ESP_OK: the buttons cannot wake the chip, so it must not sleep (call end() all the same).
esp_err_t begin();
// The expander line as a wake-up for the next step (true), or left out of it (false, or when arming fails: a line that
// stays low would end every step at once). Returns whether it is armed.
bool armExpander(bool use);
// One step: wakes after seconds at the latest. stage: 3 when the timer could not be armed, 2 when the entry itself
// failed (both: an error returned; ESP_ERR_NOT_ALLOWED when a wake-up line was already low).
esp_err_t step(uint32_t seconds, int &stage);
// The last step ended by a line, not the timer.
bool wokeByLine();
// Wake-ups off, the edge interrupts back as hal/buttons and the board set them up. On every exit.
void end();

}  // namespace hal::sleep
