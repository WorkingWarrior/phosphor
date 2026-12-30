#pragma once
// Waveshare ESP32-S3-Touch-LCD-3.49: 3.49" 172x640 IPS bar, AXS15231B over QSPI with capacitive touch on the same chip,
// PWM backlight, PCF85063 RTC, battery ADC on GPIO4, TCA9554 expander (EXIO6 = battery power latch), PWR and BOOT
// buttons. Mounted as a landscape strip: the firmware works in 640x172 and the display driver rotates into the native
// portrait panel. Frames are RGB565 little endian, row major.
//
// The pins, the buses, the board revision (V1/V2) and the order the parts are brought up in (02-target-architecture.md
// 3). Pin map and panel setup follow Waveshare's examples (Examples/Arduino/09_LVGL_V8_Test).
#include <cstddef>

#include "i2c_bsp.h"

namespace hal::board {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 172;
constexpr size_t FRAME_BYTES = (size_t)WIDTH * HEIGHT * 2;
constexpr const char *MODEL = "waveshare-touch-lcd-3.49";
constexpr const char *FRAME_FORMAT = "rgb565";

// The buttons (either key's edge calls wake, from an ISR), the expander, the RTC, the battery ADC and the touch
// controller, in this order.
void begin(void (*wake)());
// The panel (hal/display.h) and the revision it tells; aborts as hal::display::begin's caller always did.
void beginDisplay();
// What V2 moved onto the expander: the backlight enable, and the interrupt line touch and the IMU share (edge: called
// from the ISR after the touch's own edge handling, IRAM). Nothing on V1. After the UI runtime is up.
void beginExpanderLines(void (*edge)());

I2cMasterBus *bus();       // RTC, expander, IMU, audio codec
bool v2();
const char *revision();    // "v1 te=N" / "v2 te=N"
bool touchIrq();           // V2: touch reads follow the expander interrupt

}  // namespace hal::board
