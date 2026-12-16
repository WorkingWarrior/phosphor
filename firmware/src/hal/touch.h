#pragma once
// The AXS15231B's capacitive touch controller (I2C) of the Waveshare ESP32-S3-Touch-LCD-3.49. Main loop task only,
// except edgeFromIsr. Contract: architecture/gui-lvgl/02-target-architecture.md section 4.1.
//
// V1 has no touch interrupt: the controller is read on every poll. V2 routes TP_INT through the TCA9554 expander to
// one GPIO, shared with the expander's other inputs; the board owns that line and its interrupt, and calls
// edgeFromIsr on each falling edge. The controller pulses TP_INT about 70 times a second while a finger is down and
// not at all otherwise, so a new edge is the cue to read it.
#include <cstdint>

#include "driver/i2c_master.h"
#include "esp_err.h"

namespace hal::touch {

constexpr int W = 640, H = 172;  // landscape, as the product sees it

esp_err_t begin(i2c_master_bus_handle_t bus);
// V2: reads follow the interrupt line on irq_pin (low = asserted). release_latch reads the expander's input port,
// which releases that line (the board owns the expander and its lock).
void useIrq(int irq_pin, void (*release_latch)());
// One falling edge on the interrupt line. Interrupt context.
void edgeFromIsr();
// Whether the controller is worth reading now: always without the interrupt (V1) or while held (a release sends no
// pulse); after a new edge; and while the line is held low, in which case another expander input latched it and
// hides further touch edges until the input port is read, so it is read here.
bool wanted(bool held);
// Whether the loop must keep polling: held, no interrupt, an unseen edge, or the line held low.
bool active(bool held);
// True while a finger is on the glass; x, y in landscape screen coordinates.
bool read(int &x, int &y);

}  // namespace hal::touch
