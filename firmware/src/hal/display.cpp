#include "display.h"

#include <new>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_io_spi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "../boards/touch349/ExternLib/axs15231b/esp_lcd_axs15231b.h"

namespace hal::display {

namespace {

constexpr const char *TAG = "display";
constexpr spi_host_device_t HOST = SPI3_HOST;
constexpr int CS_PIN = 9, SCK_PIN = 10, D0_PIN = 11, D1_PIN = 12, D2_PIN = 13, D3_PIN = 14;
// V1 and V2 (PCB "Rev1.1") swap two pairs: backlight <-> expander INT, panel reset <-> panel TE.
constexpr int TE_OR_V1_RST_PIN = 21;
constexpr int SPI_CLOCK_HZ = 40 * 1000 * 1000;
// The panel wants the high byte of each RGB565 pixel first.
constexpr bool SWAP_BYTES = true;
constexpr size_t CHUNK_BYTES = FramePusher::CHUNK_PIXELS * sizeof(uint16_t);

class EspPanel final : public PanelPort {
 public:
  bool create()
  {
    esp_lcd_panel_io_spi_config_t io_cfg = {};
    io_cfg.cs_gpio_num = (gpio_num_t)CS_PIN;
    io_cfg.dc_gpio_num = GPIO_NUM_NC;
    io_cfg.spi_mode = 3;
    io_cfg.pclk_hz = SPI_CLOCK_HZ;
    io_cfg.trans_queue_depth = 10;
    io_cfg.on_color_trans_done = onDone;
    io_cfg.user_ctx = this;
    io_cfg.lcd_cmd_bits = 32;
    io_cfg.lcd_param_bits = 8;
    io_cfg.flags.quad_mode = true;
    if (esp_lcd_new_panel_io_spi(HOST, &io_cfg, &io_) != ESP_OK) return false;

    static const uint8_t no_param[] = { 0x00 };
    static const axs15231b_lcd_init_cmd_t init_cmds[] = {
      { 0x11, no_param, 0, 100 },  // sleep out
      { 0x29, no_param, 0, 100 },  // display on
      { 0x35, no_param, 1, 0 },    // TE on, for the revision detection
    };
    axs15231b_vendor_config_t vendor = {};
    vendor.flags.use_qspi_interface = 1;
    vendor.init_cmds = init_cmds;
    vendor.init_cmds_size = sizeof(init_cmds) / sizeof(init_cmds[0]);
    esp_lcd_panel_dev_config_t panel_cfg = {};
    panel_cfg.reset_gpio_num = GPIO_NUM_NC;
    panel_cfg.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
    panel_cfg.bits_per_pixel = 16;
    panel_cfg.vendor_config = &vendor;
    if (esp_lcd_new_panel_axs15231b(io_, &panel_cfg, &panel_) != ESP_OK) return false;
    return esp_lcd_panel_init(panel_) == ESP_OK;
  }

  esp_err_t init() { return esp_lcd_panel_init(panel_); }

  bool queue(const uint16_t *chunk, int row0, int rows) override
  {
    // The vendored driver returns the first error of its command and color transfers (local patch, see the top of
    // esp_lcd_axs15231b.c). An error means the color transfer was not queued: a chunk is one SPI transaction (the
    // bus's max_transfer_sz is one chunk), so there is no partly queued chunk.
    return esp_lcd_panel_draw_bitmap(panel_, 0, row0, FramePusher::NATIVE_W, row0 + rows, chunk) == ESP_OK;
  }

  void wait(uint32_t ms) override { xSemaphoreTake(done_sem_, pdMS_TO_TICKS(ms ? ms : 1)); }

  uint32_t nowMs() override { return (uint32_t)(esp_timer_get_time() / 1000); }

  // Deletes and rebuilds the panel IO and the panel. esp_lcd's panel_io_spi_del first collects every queued SPI
  // transaction with portMAX_DELAY (ESP-IDF 6.1, esp_lcd_panel_io_spi.c): if a transaction is truly stuck in the SPI
  // peripheral, this call does not return, and the task watchdog (5 s, panic with core dump) restarts the board. That
  // is still a controlled stop with diagnostics, and no chunk is reused before it.
  bool recover() override
  {
    ESP_LOGE(TAG, "recovering the panel IO");
    if (panel_ && esp_lcd_panel_del(panel_) != ESP_OK) return false;
    panel_ = nullptr;
    if (io_ && esp_lcd_panel_io_del(io_) != ESP_OK) return false;
    io_ = nullptr;
    while (xSemaphoreTake(done_sem_, 0) == pdTRUE) {
    }  // wake-ups of the old IO
    bool ok = create();
    ESP_LOGE(TAG, "panel IO recovery %s", ok ? "done" : "failed");
    return ok;
  }

  FramePusher *pusher = nullptr;
  SemaphoreHandle_t done_sem_ = nullptr;

 private:
  static bool onDone(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *, void *ctx)
  {
    auto *self = static_cast<EspPanel *>(ctx);
    if (self->pusher) self->pusher->onDoneFromIsr();
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(self->done_sem_, &woken);
    return woken == pdTRUE;
  }

  esp_lcd_panel_io_handle_t io_ = nullptr;
  esp_lcd_panel_handle_t panel_ = nullptr;
};

EspPanel port;
FramePusher *pusher = nullptr;

void inputPullup(int pin)
{
  gpio_config_t c = {};
  c.pin_bit_mask = 1ULL << pin;
  c.mode = GPIO_MODE_INPUT;
  c.pull_up_en = GPIO_PULLUP_ENABLE;
  gpio_config(&c);
}

// V2 wires the panel's TE output to GPIO21, where V1 has the panel reset. With TE on (0x35) the panel pulses that
// pin once a frame; only those pulses mean V2. On V1 the pull-up just keeps the reset released.
Revision detectRevision()
{
  Revision rev;
  int last = gpio_get_level((gpio_num_t)TE_OR_V1_RST_PIN);
  const int64_t t0 = esp_timer_get_time();
  while (esp_timer_get_time() - t0 < 150000) {
    int v = gpio_get_level((gpio_num_t)TE_OR_V1_RST_PIN);
    if (v != last) rev.te_edges++;
    last = v;
  }
  // 9 frames at 60 Hz = about 18 edges; far more would be noise
  rev.v2 = rev.te_edges >= 6 && rev.te_edges <= 80;
  return rev;
}

}  // namespace

esp_err_t begin(Revision &rev)
{
  inputPullup(TE_OR_V1_RST_PIN);  // TE on V2; driven only once V1 is known

  uint16_t *chunk[2];
  for (auto &c : chunk) {
    c = (uint16_t *)heap_caps_malloc(CHUNK_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!c) return ESP_ERR_NO_MEM;
  }
  port.done_sem_ = xSemaphoreCreateCounting(4, 0);
  if (!port.done_sem_) return ESP_ERR_NO_MEM;
  pusher = new (std::nothrow) FramePusher(port, chunk[0], chunk[1], SWAP_BYTES);
  if (!pusher) return ESP_ERR_NO_MEM;
  port.pusher = pusher;

  spi_bus_config_t bus = {};
  bus.data0_io_num = D0_PIN;
  bus.data1_io_num = D1_PIN;
  bus.sclk_io_num = SCK_PIN;
  bus.data2_io_num = D2_PIN;
  bus.data3_io_num = D3_PIN;
  bus.max_transfer_sz = CHUNK_BYTES;
  esp_err_t err = spi_bus_initialize(HOST, &bus, SPI_DMA_CH_AUTO);
  if (err != ESP_OK) return err;
  if (!port.create()) return ESP_FAIL;

  rev = detectRevision();
  if (rev.v2) return ESP_OK;
  // Pin and timing as in Waveshare's V1 demo (09_LVGL_V8_Test).
  const gpio_num_t rst = (gpio_num_t)TE_OR_V1_RST_PIN;
  gpio_set_level(rst, 1);
  gpio_set_direction(rst, GPIO_MODE_OUTPUT);
  vTaskDelay(pdMS_TO_TICKS(30));
  gpio_set_level(rst, 0);
  vTaskDelay(pdMS_TO_TICKS(250));
  gpio_set_level(rst, 1);
  vTaskDelay(pdMS_TO_TICKS(30));
  inputPullup(TE_OR_V1_RST_PIN);  // let go: harmless on V1, and no fight with TE should a V2 ever be missed
  return port.init();
}

PushResult push_frame(const uint16_t *landscape)
{
  if (!pusher || !landscape) return PushResult::Failed;
  return pusher->push(landscape);
}

bool faulted() { return pusher && pusher->faulted(); }
uint32_t timeouts() { return pusher ? pusher->timeouts() : 0; }
uint32_t recoveries() { return pusher ? pusher->recoveries() : 0; }

}  // namespace hal::display
