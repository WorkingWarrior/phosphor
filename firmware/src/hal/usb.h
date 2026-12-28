#pragma once
// The ESP32-S3's USB Serial/JTAG port: whether a USB host is there (SOF seen; a charger alone is not), and a wait until
// what was logged has left (before USB goes quiet in light sleep, or the battery latch opens).
#include <driver/usb_serial_jtag.h>

namespace hal::usb {

inline bool hostConnected() { return usb_serial_jtag_is_connected(); }
inline void flush(int ms) { usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(ms)); }

}  // namespace hal::usb
