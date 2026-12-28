#pragma once
// The TCA9554 I/O expander of the Waveshare ESP32-S3-Touch-LCD-3.49: the battery power latch (EXIO6), the speaker
// amplifier (EXIO7), on V2 the backlight boost converter enable (EXIO1), and its interrupt output (any input that
// changes: TP_INT on EXIO0, the IMU on EXIO2/3, the RTC on EXIO4) on one GPIO. Contract: architecture/gui-lvgl/
// 02-target-architecture.md section 4.1 (hal/expander).
//
// Every access is a read-modify-write under one mutex: the radio task (amplifier) and the main loop both get here.
#include "../hw/i2c_bsp.h"

namespace hal::expander {

constexpr int EXIO_V2_BL_EN = 1;
constexpr int EXIO_BATTERY_LATCH = 6;
constexpr int EXIO_AMP = 7;
constexpr int V2_INT_PIN = 8;  // V2: the expander's interrupt output, low while asserted

// Adds the device on bus, closes the battery latch, switches the amplifier off and makes both outputs. False when
// the chip does not answer (then every other call does nothing).
bool begin(I2cMasterBus *bus);
bool present();
void setOutput(int bit, bool on);
// Makes one more pin an output (it keeps the level set before).
void makeOutput(int bit);
// The battery switch only stays closed while EXIO6 is high: on battery the board switches itself off when it opens.
inline void setPowerLatch(bool closed) { setOutput(EXIO_BATTERY_LATCH, closed); }
inline void setAmp(bool on) { setOutput(EXIO_AMP, on); }
// Reads the input port, which releases the interrupt line.
void clearIrq();

// For a sequence that must not be interleaved with other users (the night sleep's entry): lock, then the *Locked
// calls, then unlock.
void lock();
void unlock();
bool clearIrqLocked();  // false when the read failed

}  // namespace hal::expander
