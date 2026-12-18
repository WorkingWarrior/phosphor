#ifdef BOARD_TOUCH349

// Pages drawn on the 640x172 strip itself with U8g2: clock, system info, text message, setup, notices, and the
// brightness overlay. Pushed images are full RGB565 pictures and go to the panel untouched (the overlay
// is drawn over a copy).

#include <qrcode.h>
#include <stdio.h>
#include <algorithm>
#include "../../core/Str.h"
#include <esp_heap_caps.h>
#include <esp_chip_info.h>
#include <esp_clk_tree.h>
#include <esp_timer.h>
#include "Touch349Board.h"
#include "../../ui/components/banner.h"
#include "../../ui/components/brightness_overlay.h"
#include "../../ui/components/volume_overlay.h"
#include "../../ui/screens/screens.h"
#include "../../ui/runtime/runtime.h"
#include "../../ui/theme/styles.h"
#include "../../core/net.h"

#include "gadget/Apps.h"
#include "gadget/Settings.h"
#include "gadget/Theme.h"
#include "../../core/Weekday.h"

static constexpr int W = Touch349Board::WIDTH;
static constexpr int H = Touch349Board::HEIGHT;
static constexpr int MARGIN = 20;

// Set by each public entry point; the drawing helpers below share it.
static u8g2_t *u8g2 = nullptr;


// Largest first; the message page picks the biggest one that fits.
static const uint8_t *MESSAGE_FONTS[] = { u8g2_font_helvB24_te, u8g2_font_helvB18_te, u8g2_font_helvB14_te,
                                          u8g2_font_helvB12_te, u8g2_font_helvR10_te };
#define MAX_LINES 8

static void drawCentered(int y, const char *text)
{
  int x = (W - u8g2_GetUTF8Width(u8g2, text)) / 2;
  u8g2_DrawUTF8(u8g2, x < 0 ? 0 : x, y, text);
}

static void drawBattery(int x, int y)
{
  int level = std::max(state.batt_pct, 0);
  u8g2_DrawFrame(u8g2, x, y, 34, 16);
  u8g2_DrawBox(u8g2, x + 34, y + 4, 3, 8);
  u8g2_DrawBox(u8g2, x + 2, y + 2, (30 * level) / 100, 12);
  char text[16];
  snprintf(text, sizeof(text), "%d%%", level);
  u8g2_SetFont(u8g2, u8g2_font_helvB12_te);
  u8g2_DrawUTF8(u8g2, x - u8g2_GetUTF8Width(u8g2, text) - 6, y + 14, text);
  if (state.charging) {  // a small bolt over the cell, in the background colour so it cuts out of the fill
    u8g2_SetDrawColor(u8g2, 2);
    u8g2_DrawTriangle(u8g2, x + 18, y + 2, x + 12, y + 9, x + 18, y + 9);
    u8g2_DrawTriangle(u8g2, x + 16, y + 7, x + 22, y + 7, x + 16, y + 14);
    u8g2_SetDrawColor(u8g2, 1);
  }
}

// Three bars by signal strength; a crossed box when offline. Returns the left edge.
static int drawWifi(int right, int y)
{
  int x = right - 20;
  if (!Net_Connected()) {
    u8g2_DrawFrame(u8g2, x, y + 2, 14, 14);
    u8g2_DrawLine(u8g2, x, y + 2, x + 13, y + 15);
    u8g2_DrawLine(u8g2, x, y + 15, x + 13, y + 2);
    return x;
  }
  int rssi = Net_Rssi();
  int bars = rssi > -60 ? 3 : rssi > -70 ? 2 : 1;
  for (int i = 0; i < 3; i++) {
    int h = 6 + i * 5;
    int bx = x + i * 7;
    if (i < bars) {
      u8g2_DrawBox(u8g2, bx, y + 16 - h, 5, h);
    } else {
      u8g2_DrawFrame(u8g2, bx, y + 16 - h, 5, h);
    }
  }
  return x;
}

// Battery and Wi-Fi status at the right edge, starting at y.
static void drawStatus(int y)
{
  drawBattery(W - MARGIN - 38, y);
  u8g2_SetFont(u8g2, u8g2_font_helvB12_te);
  char pct[16];
  snprintf(pct, sizeof(pct), "%d%%", std::max(state.batt_pct, 0));
  int battery_left = W - MARGIN - 38 - u8g2_GetUTF8Width(u8g2, pct) - 6;
  drawWifi(battery_left - 12, y - 1);
}

static void drawHeader(const char *title)
{
  u8g2_SetFont(u8g2, u8g2_font_helvB14_te);
  u8g2_DrawUTF8(u8g2, MARGIN, 28, title);
  drawStatus(12);
  u8g2_DrawHLine(u8g2, MARGIN, 38, W - 2 * MARGIN);
}

static void drawClockPage(const DateTime &now)
{
  char text[48];

  u8g2_SetFont(u8g2, u8g2_font_logisoso92_tn);
  snprintf(text, sizeof(text), "%02d:%02d", now.hour, now.minute);
  u8g2_DrawStr(u8g2, MARGIN, 128, text);
  int right_x = MARGIN + u8g2_GetStrWidth(u8g2, text) + 44;

  drawStatus(12);

  u8g2_SetFont(u8g2, u8g2_font_helvB24_te);
  u8g2_DrawUTF8(u8g2, right_x, 86, Lang().weekday_long[weekday(now.year, now.month, now.day)]);
  u8g2_SetFont(u8g2, u8g2_font_helvB18_te);
  snprintf(text, sizeof(text), "%d %s %d", now.day, Lang().month_long[now.month - 1], now.year);
  u8g2_DrawUTF8(u8g2, right_x, 116, text);

  int bar_w = W - 2 * MARGIN;
  u8g2_DrawFrame(u8g2, MARGIN, 150, bar_w, 6);
  u8g2_DrawBox(u8g2, MARGIN, 150, (bar_w * now.second) / 59, 6);
}

static void drawInfoPage(const DateTime &now)
{
  char text[80];

  drawHeader("Sistem");
  u8g2_SetFont(u8g2, u8g2_font_6x13_te);

  int y = 62;
  int x = MARGIN;
  const int step = 20;
  const int value_dx = 82;
  auto row = [&](const char *label, const char *value) {
    u8g2_DrawUTF8(u8g2, x, y, label);
    u8g2_DrawUTF8(u8g2, x + value_dx, y, value);
    y += step;
  };

  snprintf(text, sizeof(text), "%s.local", state.name.c_str());
  row(T("Name"), text);
  if (Net_Connected()) {
    snprintf(text, sizeof(text), "%s  (%d dBm)", Net_Ip().c_str(), Net_Rssi());
  } else {
    snprintf(text, sizeof(text), "%s", T("not connected"));
  }
  row("Wi-Fi", text);
  row(T("Firmware"), FW_VERSION);
  esp_chip_info_t chip;
  esp_chip_info(&chip);
  uint32_t cpu_hz = 0;
  esp_clk_tree_src_get_freq_hz(SOC_MOD_CLK_CPU, ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED, &cpu_hz);
  snprintf(text, sizeof(text), "ESP32-S3 rev %d, %lu MHz", chip.revision, (unsigned long)(cpu_hz / 1000000));
  row(T("Chip"), text);
  snprintf(text, sizeof(text), "%04d-%02d-%02d %02d:%02d:%02d", now.year, now.month, now.day, now.hour, now.minute, now.second);
  row(T("Time"), text);

  y = 62;
  x = W / 2 + 10;
  snprintf(text, sizeof(text), T("%u / %u KB free"), (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024), (unsigned)(heap_caps_get_total_size(MALLOC_CAP_SPIRAM) / 1024));
  row("PSRAM", text);
  snprintf(text, sizeof(text), T("%u KB free"), (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  row("Heap", text);
  snprintf(text, sizeof(text), "%.2f V (%%%d)", state.batt_v, state.batt_pct);
  row(T("Battery"), text);
  snprintf(text, sizeof(text), T("%lu min"), (unsigned long)((esp_timer_get_time() / 1000) / 60000));
  row(T("Uptime"), text);

  u8g2_DrawUTF8(u8g2, MARGIN, 160, T("Tap: next page · PWR: screen on/off · BOOT: brightness, hold 5 s: reset Wi-Fi"));
}

// Word-wraps text for the current font. Returns the line count, or -1 if it needs more than max_lines.
static int wrapText(const std::string &text, int max_w, std::string *lines, int max_lines)
{
  int count = 0;
  std::string line;
  int n = text.length();
  int i = 0;
  while (true) {
    int j = i;
    while (j < n && text[j] != ' ' && text[j] != '\n') {
      j++;
    }
    std::string word = str::sub(text, i, j);
    std::string candidate = line.length() ? line + " " + word : word;
    if (!line.length() || u8g2_GetUTF8Width(u8g2, candidate.c_str()) <= max_w) {
      line = candidate;
    } else {
      if (count >= max_lines) {
        return -1;
      }
      lines[count++] = line;
      line = word;
    }
    if (j >= n || text[j] == '\n') {
      if (count >= max_lines) {
        return -1;
      }
      lines[count++] = line;
      line = "";
      if (j >= n) {
        break;
      }
    }
    i = j + 1;
  }
  return count;
}

static void drawMessagePage()
{
  int top = 14;
  if (state.message_title.length()) {
    drawHeader(state.message_title.c_str());
    top = 46;
  }
  const int bottom = 148;
  const int max_w = W - 2 * MARGIN;

  std::string lines[MAX_LINES];
  int count = 0;
  int line_h = 0;
  const int font_count = sizeof(MESSAGE_FONTS) / sizeof(MESSAGE_FONTS[0]);
  for (int f = 0; f < font_count; f++) {
    u8g2_SetFont(u8g2, MESSAGE_FONTS[f]);
    line_h = u8g2_GetAscent(u8g2) - u8g2_GetDescent(u8g2) + 6;
    int max_lines = std::min((bottom - top) / line_h, MAX_LINES);
    count = wrapText(state.message, max_w, lines, max_lines);
    bool fits = count > 0;
    for (int k = 0; fits && k < count; k++) {
      fits = u8g2_GetUTF8Width(u8g2, lines[k].c_str()) <= max_w;
    }
    if (fits || f == font_count - 1) {
      if (count < 0) {
        count = max_lines;  // smallest font still too long: show what fits
      }
      break;
    }
  }

  int block_h = count * line_h;
  int y = top + ((bottom - top) - block_h) / 2 + u8g2_GetAscent(u8g2);
  for (int k = 0; k < count; k++) {
    if (count <= 2) {
      drawCentered(y, lines[k].c_str());
    } else {
      u8g2_DrawUTF8(u8g2, MARGIN, y, lines[k].c_str());
    }
    y += line_h;
  }

  u8g2_SetFont(u8g2, u8g2_font_6x13_te);
  drawCentered(166, T("Tap: back to the clock"));
}

void Touch349Board::render(const DateTime &now)
{
  if (state.mode == Mode::Clock || state.mode == Mode::Timer || state.mode == Mode::Radio ||
      Gadget_IsScene(state.mode) || (state.mode == Mode::Weather && Gadget_WeatherNative()) ||
      state.mode == Mode::Tools || state.mode == Mode::Play || (state.mode == Mode::App && Apps_Native())) {
    if (!ui::isOwner()) {  // an HTTP handler: LVGL is the main loop's, which redraws on its next pass
      state.dirty = true;
      return;
    }
    if (renderNative(now)) return;
    // Degraded (no LVGL): the system clock page below (transitional, goes with the legacy renderer).
  } else if (Gadget_Draws(state.mode)) {
    Gadget_Render(now);
    pushCanvas();
    return;
  }
  if (state.mode == Mode::Image) {
    show((const uint16_t *)state.image);
    return;
  }
  u8g2 = page_.u8g2();
  u8g2_ClearBuffer(u8g2);
  u8g2_SetDrawColor(u8g2, 1);
  switch (state.mode) {
    case Mode::Info: drawInfoPage(now); break;
    case Mode::Message: drawMessagePage(); break;
    default:
      // Degraded: the native pages fall back to the system clock
      if (state.mode == Mode::Clock || state.mode == Mode::Timer || state.mode == Mode::Weather ||
          state.mode == Mode::Radio || Gadget_IsScene(state.mode) || state.mode == Mode::Tools ||
          state.mode == Mode::Play || state.mode == Mode::App)
        drawClockPage(now);
      break;
  }
  u8g2_SendBuffer(u8g2);
  pushCanvas();
}

// The native pages (ui/screens): clock, timer, weather, radio (batch 3a), the scenes (3b), the Tools and Play menus and
// the tools (3c). False in Degraded.
bool Touch349Board::renderNative(const DateTime &now)
{
  ui::screens::setTheme((ui::theme::Id)theme::current());
  if (int g = Gadget_Gallery()) {
    if (!ui::screens::gallery(g == 2)) return false;
    ui::showNative(true);
    if (display_on_) ui::commit();
    return true;
  }
  if (!ui::nativeLayer()) return false;
  if (state.mode == Mode::Timer) {
    model::TimerView v;
    Gadget_TimerView(v);
    bool changed = false;
    const uint16_t *art = Gadget_TimerArt(ui::screens::current() != ui::screens::Kind::Timer, changed);
    ui::screens::timer(v, art, changed);
  } else if (state.mode == Mode::Weather) {
    model::WeatherView v;
    Gadget_WeatherView(v);
    ui::screens::WeatherArt art;
    Gadget_WeatherArt(ui::screens::current() != ui::screens::Kind::Weather, art);
    ui::screens::weather(v, art);
  } else if (state.mode == Mode::Tools || state.mode == Mode::Play) {
    if (Apps_Count(state.mode) == 0) {  // /page play while no game is listed
      state.mode = Mode::Clock;
      state.dirty = true;
      return true;
    }
    model::MenuView v;
    Apps_MenuView(state.mode, v);
    ui::screens::menu(v);
  } else if (state.mode == Mode::App) {
    model::ToolView v;
    if (Apps_ToolView(v)) ui::screens::tool(v);
    else if (!Apps_Show()) return false;
  } else if (Gadget_IsScene(state.mode)) {
    model::SceneView v;
    Gadget_SceneView(now, v);
    ui::screens::scene(v, Gadget_SceneArt());
  } else if (state.mode == Mode::Radio) {
    model::RadioView v;
    Gadget_RadioView(now, v);
    ui::screens::RadioArt art;
    Gadget_RadioArt(ui::screens::current() != ui::screens::Kind::Radio, art);
    ui::screens::radio(v, art);
  } else {
    model::ClockView v;
    Gadget_ClockView(now, v);
    ui::screens::clock(v, Gadget_ClockArt());
  }
  ui::showNative(true);
  syncOverlays(true);
  if (!display_on_) return true;
  if (unfold_next_) setDuty(lightPct());  // the unfold transition is the bridge's (a frame copy); a native page just lights
  unfold_next_ = false;
  ui::commit();
  return true;
}

// The overlays (ui/components) follow the board's state; the theme follows the saved legacy theme (same order) until
// the screens own it. A theme switch deletes what uses the old styles first (02 5.5). The volume and banner overlays
// are the native pages' (the legacy pages draw their own).
void Touch349Board::syncOverlays(bool native)
{
  ui::screens::setTheme((ui::theme::Id)theme::current());
  if (level_until_ms_ && display_on_) {
    ui::components::brightnessShow(light_.brightness(), LEVELS, LEVEL_COUNT, T("BRIGHTNESS"));
  } else {
    ui::components::brightnessHide();
  }
  int volume = -1;
  std::string banner;
  if (native) Gadget_Overlays(volume, banner);
  if (volume >= 0) ui::components::volumeShow(volume, T("VOL"));
  else ui::components::volumeHide();
  if (!banner.empty()) ui::components::bannerShow(banner.c_str());
  else ui::components::bannerHide();
}

static int qr_x, qr_y, qr_box;

static void drawQr(esp_qrcode_handle_t qrcode)
{
  int size = esp_qrcode_get_size(qrcode);
  int scale = qr_box / (size + 2);
  int offset = (qr_box - size * scale) / 2;
  for (int my = 0; my < size; my++) {
    for (int mx = 0; mx < size; mx++) {
      if (esp_qrcode_get_module(qrcode, mx, my)) {
        u8g2_DrawBox(u8g2, qr_x + offset + mx * scale, qr_y + offset + my * scale, scale, scale);
      }
    }
  }
}

void Touch349Board::showSetup(const char *ap_name)
{
  setDisplayOn(true);  // the portal needs someone to read it
  u8g2 = page_.u8g2();
  u8g2_ClearBuffer(u8g2);
  u8g2_SetDrawColor(u8g2, 1);
  u8g2_SetFont(u8g2, u8g2_font_helvB18_te);
  u8g2_DrawUTF8(u8g2, MARGIN, 30, T("Wi-Fi setup"));
  u8g2_DrawHLine(u8g2, MARGIN, 40, W - 2 * MARGIN);

  u8g2_SetFont(u8g2, u8g2_font_helvR10_te);
  int y = 64;
  u8g2_DrawUTF8(u8g2, MARGIN, y, T("1. Join this network with your phone, or scan the QR code:"));
  y += 20;
  u8g2_SetFont(u8g2, u8g2_font_helvB12_te);
  u8g2_DrawUTF8(u8g2, MARGIN + 14, y, ap_name);
  y += 22;
  u8g2_SetFont(u8g2, u8g2_font_helvR10_te);
  u8g2_DrawUTF8(u8g2, MARGIN, y, T("2. On the page that opens: Configure WiFi, pick your network, enter its password"));
  y += 20;
  u8g2_DrawUTF8(u8g2, MARGIN, y, T("3. Device name, e.g. desk (then open desk.local/settings)"));
  y += 20;
  u8g2_DrawUTF8(u8g2, MARGIN, y, T("4. Save"));

  u8g2_SetFont(u8g2, u8g2_font_6x13_te);
  u8g2_DrawUTF8(u8g2, MARGIN, 162, T("If no page opens, go to 192.168.4.1 in a browser"));

  qr_box = 116;
  qr_x = W - qr_box - MARGIN;
  qr_y = 48;
  char payload[64];
  snprintf(payload, sizeof(payload), "WIFI:T:nopass;S:%s;;", ap_name);
  esp_qrcode_config_t cfg = {};
  cfg.display_func = drawQr;
  cfg.max_qrcode_version = 6;
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_LOW;
  esp_qrcode_generate(&cfg, payload);

  u8g2_SendBuffer(u8g2);
  pushCanvas();
}

void Touch349Board::showNotice(const char *title, const char *line)
{
  u8g2 = page_.u8g2();
  u8g2_ClearBuffer(u8g2);
  u8g2_SetDrawColor(u8g2, 1);
  u8g2_SetFont(u8g2, u8g2_font_helvB24_te);
  drawCentered(84, title);
  u8g2_SetFont(u8g2, u8g2_font_helvR12_te);
  drawCentered(118, line);
  u8g2_SendBuffer(u8g2);
  pushCanvas();
}

#endif  // BOARD_TOUCH349
