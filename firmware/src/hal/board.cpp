#ifdef BOARD_TOUCH349

#include "board.h"

#include <cstdio>
#include <esp_attr.h>
#include <esp_err.h>
#include <esp_log.h>

#include "battery.h"
#include "buttons.h"
#include "display.h"
#include "expander.h"
#include "gpio_input.h"
#include "rtc.h"
#include "touch.h"

#define I2C_SCL_PIN 48
#define I2C_SDA_PIN 47
#define TOUCH_SCL_PIN 18
#define TOUCH_SDA_PIN 17

namespace hal::board {

namespace {

I2cMasterBus &mainBus()
{
  static I2cMasterBus b(I2C_SCL_PIN, I2C_SDA_PIN, 0);
  return b;
}

I2cMasterBus &touchBus()
{
  static I2cMasterBus b(TOUCH_SCL_PIN, TOUCH_SDA_PIN, 1);
  return b;
}

bool is_v2 = false;
bool touch_irq = false;
char rev_info[24] = "";
void (*expander_edge)() = nullptr;

// Edges on the expander interrupt line (V2): touch (hal/touch.h) and the IMU's wake-up interrupt share it.
void IRAM_ATTR exioIsr(void *)
{
  hal::touch::edgeFromIsr();
  if (expander_edge) expander_edge();
}

}  // namespace

void begin(void (*wake)())
{
  hal::buttons::begin(wake);
  hal::expander::begin(&mainBus());
  hal::rtc::begin(&mainBus());
  Adc_PortInit();
  hal::touch::begin(touchBus().Get_I2cBusHandle());
}

void beginDisplay()
{
  hal::display::Revision rev;
  ESP_ERROR_CHECK(hal::display::begin(rev));
  is_v2 = rev.v2;
  snprintf(rev_info, sizeof(rev_info), "%s te=%d", is_v2 ? "v2" : "v1", rev.te_edges);
  ESP_LOGI("touch349", "board %s", rev_info);
}

void beginExpanderLines(void (*edge)())
{
  if (!is_v2) return;
  // Reset is on the expander there and not needed; the backlight enable is too.
  expander_edge = edge;
  hal::expander::setOutput(hal::expander::EXIO_V2_BL_EN, true);
  hal::gpio_input::pullup(hal::expander::V2_INT_PIN, GPIO_INTR_NEGEDGE, exioIsr);
  touch_irq = true;
  if (hal::expander::present()) {
    hal::touch::useIrq(hal::expander::V2_INT_PIN, hal::expander::clearIrq);
    hal::expander::makeOutput(hal::expander::EXIO_V2_BL_EN);
  } else {
    hal::touch::useIrq(hal::expander::V2_INT_PIN, nullptr);
  }
}

I2cMasterBus *bus() { return &mainBus(); }
bool v2() { return is_v2; }
const char *revision() { return rev_info; }
bool touchIrq() { return touch_irq; }

}  // namespace hal::board

#endif
