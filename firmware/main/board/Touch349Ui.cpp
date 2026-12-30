#ifdef BOARD_TOUCH349

// The system pages (batch 3e): information, message, pushed image, setup and notices are native screens
// (ui/screens/system_screen), the settings page too (ui/screens/settings_screen, its view from model/settings_menu) built from views made here; the runtime's Degraded mode (no LVGL) gets a plain text page
// (ui/screens/degraded) drawn into the canvas instead. The brightness, volume and banner
// overlays follow the board's state (syncOverlays).

#include <stdio.h>
#include <algorithm>
#include <esp_heap_caps.h>
#include <esp_chip_info.h>
#include <esp_clk_tree.h>
#include <esp_timer.h>
#include "Touch349Board.h"
#include "../../src/hal/backlight.h"
#include "../../src/ui/components/banner.h"
#include "../../src/ui/components/brightness_overlay.h"
#include "../../src/ui/components/volume_overlay.h"
#include "../../src/ui/screens/degraded.h"
#include "../../src/ui/screens/screens.h"
#include "../../src/ui/runtime/runtime.h"
#include "../../src/ui/theme/styles.h"
#include "../../src/core/net.h"

#include "../../src/app/settings/Settings.h"
#include "../../src/model/settings_menu.h"
#include "../../src/model/ui_model.h"
#include "../../src/ui/screens/page_art.h"
#include "../model_host.h"
#include "../pages/Theme.h"
#include "../../src/hal/weekday.h"

static constexpr int W = Touch349Board::WIDTH;
static constexpr int H = Touch349Board::HEIGHT;

// ---------------------------------------------------------------------------------------------------------------------
// Views
// ---------------------------------------------------------------------------------------------------------------------

static model::StatusView statusView()
{
  model::StatusView v;
  v.batt_pct = std::clamp(state.batt_pct, 0, 100);
  v.charging = state.charging;
  if (Net_Connected()) {
    int rssi = Net_Rssi();
    v.wifi_bars = rssi > -60 ? 3 : rssi > -70 ? 2 : 1;
  }
  return v;
}

static void infoView(const DateTime &now, model::InfoView &v)
{
  char text[80];
  int n = 0;
  auto row = [&](const char *label, const char *value) {
    v.label[n] = label;
    v.value[n] = value;
    n++;
  };
  v.title = T("SYSTEM");
  v.status = statusView();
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
  v.left_rows = n;
  snprintf(text, sizeof(text), T("%u / %u KB free"), (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024), (unsigned)(heap_caps_get_total_size(MALLOC_CAP_SPIRAM) / 1024));
  row("PSRAM", text);
  snprintf(text, sizeof(text), T("%u KB free"), (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  row("Heap", text);
  snprintf(text, sizeof(text), "%.2f V (%d%%)", state.batt_v, state.batt_pct);
  row(T("Battery"), text);
  snprintf(text, sizeof(text), T("%lu min"), (unsigned long)((esp_timer_get_time() / 1000) / 60000));
  row(T("Uptime"), text);
  v.rows = n;
  v.hint = T("Tap: next page · PWR: screen on/off · BOOT: brightness, hold 5 s: reset Wi-Fi");
}

static void messageView(model::MessageView &v)
{
  v.title = model::nav().message_title;
  v.status = statusView();
  v.text = model::nav().message;
  v.hint = T("Tap: back to the clock");
}

static void setupView(const char *ap_name, model::SetupView &v)
{
  v.title = T("Wi-Fi setup");
  v.steps[0] = T("1. Join this network with your phone, or scan the QR code:");
  v.steps[1] = T("2. On the page that opens: Configure WiFi, pick your network, enter its password");
  v.steps[2] = T("3. Device name, e.g. desk (then open desk.local/settings)");
  v.steps[3] = T("4. Save");
  v.network = ap_name;
  v.footer = T("If no page opens, go to 192.168.4.1 in a browser");
  v.qr = std::string("WIFI:T:nopass;S:") + ap_name + ";;";
}

// ---------------------------------------------------------------------------------------------------------------------
// Degraded (no LVGL): plain text pages (ui/screens/degraded) into the board's canvas, sent as they are
// ---------------------------------------------------------------------------------------------------------------------

static const ui::theme::ThemeDef &degradedTheme() { return ui::theme::def((ui::theme::Id)theme::current()); }

static void degradedPage(uint16_t *cv, const std::string &title, const std::string &text, const std::string &hint)
{
  ui::screens::degradedPage(cv, degradedTheme(), title.c_str(), text.c_str(), hint.c_str());
}

static void degradedClock(uint16_t *cv, const DateTime &now)
{
  char time[8], date[48];
  snprintf(time, sizeof(time), "%02d:%02d", now.hour, now.minute);
  snprintf(date, sizeof(date), "%s %d %s %d", Lang().weekday_long[weekday(now.year, now.month, now.day)], now.day,
           Lang().month_long[now.month - 1], now.year);
  ui::screens::degradedClock(cv, degradedTheme(), time, date);
}

static void degradedInfo(uint16_t *cv, const DateTime &now)
{
  model::InfoView v;
  infoView(now, v);
  std::string text;
  for (int i = 0; i < v.rows; i++) text += v.label[i] + ": " + v.value[i] + "\n";
  degradedPage(cv, v.title, text, v.hint);
}

static void degradedSettings(uint16_t *cv)
{
  model::SettingsView v;
  model::settings_menu::view(v);
  std::string text = v.panel == model::SettingsView::Panel::Value ? v.what + "\n" + v.value + "\n" + v.note
                                                                   : v.lines[0] + "\n" + v.lines[1] + "\n" + v.lines[2] + "\n" + v.lines[3];
  degradedPage(cv, v.panel == model::SettingsView::Panel::Value ? v.rows[v.sel - v.top] : v.title, text, std::string());
}

void Touch349Board::render(const DateTime &now)
{
  if (!ui::isOwner()) {  // not the main loop (defensive: HTTP goes through DeviceApi's queue); it redraws next pass
    state.dirty = true;
    return;
  }
  if (renderNative(now)) return;
  // Degraded (no LVGL): a plain page (ui/screens/degraded) or the pushed image, sent as it is
  if (model::nav().page == Page::Image) {
    show((const uint16_t *)state.image);
    return;
  }
  if (model::nav().page == Page::Info) {
    degradedInfo(canvas_, now);
  } else if (model::nav().page == Page::Message) {
    model::MessageView v;
    messageView(v);
    degradedPage(canvas_, v.title, v.text, v.hint);
  } else if (model::nav().page == Page::Settings) {
    degradedSettings(canvas_);
  } else {
    degradedClock(canvas_, now);
  }
  pushCanvas();
}

// The native pages (ui/screens): clock, timer, weather, radio (batch 3a), the scenes (3b), the Tools and Play menus and
// the tools (3c), the games (3d), information, message, pushed image, settings and the forecast (3e). False in Degraded.
bool Touch349Board::renderNative(const DateTime &now)
{
  ui::screens::setTheme(ui::theme::def((ui::theme::Id)theme::current()));
  if (int g = model::pages::gallery()) {
    if (!ui::screens::gallery(g == 2)) return false;
    if (display_on_) ui::commit();
    return true;
  }
  if (!ui::nativeLayer()) return false;
  bool overlays = true;
  if (model::nav().page == Page::Info) {
    model::InfoView v;
    infoView(now, v);
    ui::screens::info(v);
  } else if (model::nav().page == Page::Message) {
    model::MessageView v;
    messageView(v);
    ui::screens::message(v);
  } else if (model::nav().page == Page::Image) {
    ui::screens::image((const uint16_t *)state.image);
    overlays = false;  // a picture as it was sent (the brightness overlay still shows over it)
  } else if (model::nav().page == Page::Settings) {
    model::SettingsView v;
    model::settings_menu::view(v);
    ui::screens::settings(v);
  } else if (model::nav().page == Page::Timer) {
    model::TimerView v;
    model::pages::timerView(v);
    bool changed = false;
    const uint16_t *art = ui::screens::timerArt(ui::screens::current() != ui::screens::Kind::Timer, changed);
    ui::screens::timer(v, art, changed);
  } else if (model::nav().page == Page::Weather) {
    model::WeatherView v;
    model::pages::weatherView(v);
    if (model::pages::forecastOn()) {
      ui::screens::forecast(v);
    } else {
      ui::screens::WeatherArt art;
      ui::screens::weatherArt(ui::screens::current() != ui::screens::Kind::Weather, art);
      ui::screens::weather(v, art);
    }
  } else if (model::nav().page == Page::Tools || model::nav().page == Page::Play) {
    if (model::apps::count(model::nav().page) == 0) {  // /page play while no game is listed
      model::nav().page = Page::Clock;
      state.dirty = true;
      return true;
    }
    model::MenuView v;
    model::apps::menuView(model::nav().page, v);
    ui::screens::menu(v);
  } else if (model::nav().page == Page::App) {
    model::ToolView v;
    if (model::apps::toolView(v)) ui::screens::tool(v);
    else if (!ui::screens::app()) return false;
  } else if (model::pages::isScene(model::nav().page)) {
    model::SceneView v;
    ui::screens::sceneView(modelTime(now), v);
    ui::screens::scene(v, ui::screens::sceneArt());
  } else if (model::nav().page == Page::Radio) {
    model::RadioView v;
    model::pages::radioView(modelTime(now), v);
    ui::screens::radioStep(v);
    ui::screens::RadioArt art;
    ui::screens::radioArt(ui::screens::current() != ui::screens::Kind::Radio, art);
    ui::screens::radio(v, art);
  } else {
    model::ClockView v;
    model::pages::clockView(modelTime(now), v);
    ui::screens::clock(v, ui::screens::clockArt());
  }
  presentNative(overlays);
  return true;
}

// The native screen just built goes to the panel now (also from setup and notices, which block the loop after).
void Touch349Board::presentNative(bool overlays)
{
  syncOverlays(overlays);
  if (!display_on_) return;
  if (unfold_next_) hal::backlight::set(lightPct());  // the unfold is Degraded's (show()); a native page just lights
  unfold_next_ = false;
  ui::commit();
}

// The overlays (ui/components) follow the board's state; the theme follows the saved legacy theme (same order) until
// the screens own it. A theme switch deletes what uses the old styles first (02 5.5). The volume and banner overlays
// are hidden while a Degraded page is up.
void Touch349Board::syncOverlays(bool native)
{
  ui::screens::setTheme(ui::theme::def((ui::theme::Id)theme::current()));
  if (level_until_ms_ && display_on_) {
    ui::components::brightnessShow(light_.brightness(), LEVELS, LEVEL_COUNT, T("BRIGHTNESS"));
  } else {
    ui::components::brightnessHide();
  }
  int volume = -1;
  std::string banner;
  if (native) model::pages::overlays(volume, banner);
  if (volume >= 0) ui::components::volumeShow(*ui::screens::themeDef(), volume, T("VOL"));
  else ui::components::volumeHide();
  if (!banner.empty()) ui::components::bannerShow(*ui::screens::themeDef(), banner.c_str());
  else ui::components::bannerHide();
}

// Setup and notices are shown by the code that then blocks the loop (the portal, a restart, a cut-off), so they go to
// the panel at once. From another task (none today) the page is only marked for a redraw, as show() does.
void Touch349Board::showSetup(const char *ap_name)
{
  setDisplayOn(true);  // the portal needs someone to read it
  model::SetupView v;
  setupView(ap_name, v);
  if (!ui::isOwner()) {
    state.dirty = true;
    return;
  }
  ui::screens::setTheme(ui::theme::def((ui::theme::Id)theme::current()));
  if (ui::screens::setup(v)) {
    presentNative(false);
    return;
  }
  std::string text = v.steps[0] + "\n  " + v.network + "\n" + v.steps[1] + "\n" + v.steps[2] + "\n" + v.steps[3];
  degradedPage(canvas_, v.title, text, v.footer);  // Degraded: the steps without the QR code
  pushCanvas();
}

void Touch349Board::showNotice(const char *title, const char *line)
{
  if (!ui::isOwner()) {
    state.dirty = true;
    return;
  }
  model::NoticeView v;
  v.title = title;
  v.line = line;
  ui::screens::setTheme(ui::theme::def((ui::theme::Id)theme::current()));
  if (ui::screens::notice(v)) {
    presentNative(false);
    return;
  }
  degradedPage(canvas_, std::string(), v.title + "\n" + v.line, std::string());
  pushCanvas();
}

#endif  // BOARD_TOUCH349
