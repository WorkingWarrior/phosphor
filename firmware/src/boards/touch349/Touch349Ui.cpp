#ifdef BOARD_TOUCH349

// The system pages (batch 3e): information, message, pushed image, setup and notices are native screens
// (ui/screens/system_screen), the settings page too (ui/screens/settings_screen, its view from gadget/SettingsUi) built from views made here; the runtime's Degraded mode (no LVGL) gets a plain text page
// drawn with the legacy kit instead (transitional: it goes with the legacy renderer). The brightness, volume and banner
// overlays follow the board's state (syncOverlays).

#include <stdio.h>
#include <algorithm>
#include <esp_heap_caps.h>
#include <esp_chip_info.h>
#include <esp_clk_tree.h>
#include <esp_timer.h>
#include "Touch349Board.h"
#include "../../hal/backlight.h"
#include "../../ui/components/banner.h"
#include "../../ui/components/brightness_overlay.h"
#include "../../ui/components/volume_overlay.h"
#include "../../ui/fx/text_fit.h"
#include "../../ui/screens/screens.h"
#include "../../ui/runtime/runtime.h"
#include "../../ui/theme/styles.h"
#include "../../core/net.h"

#include "gadget/Apps.h"
#include "../../app/settings/Settings.h"
#include "gadget/SettingsUi.h"
#include "gadget/Theme.h"
#include "gadget/Vfd.h"
#include "../../core/Weekday.h"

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
  v.title = state.message_title;
  v.status = statusView();
  v.text = state.message;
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
// Degraded (no LVGL): plain text pages in the legacy kit, into the board's canvas (transitional)
// ---------------------------------------------------------------------------------------------------------------------

static void degradedLines(const std::string &text, int y0, int y1, int max_p)
{
  ui::fx::Face face = (ui::fx::Face)ui::theme::current().text;
  ui::fx::TextFit fit = ui::fx::fitText(face, text.c_str(), W - 40, y1 - y0, max_p, 1);
  int lh = (ui::fx::glyphSet(face).h + 4) * fit.p;
  int y = y0;
  for (const std::string &line : fit.lines) {
    vfd::text(line.c_str(), 20, y + 2 * fit.p, fit.p, vfd::LIT_INK);
    y += lh;
  }
}

static void degradedPage(uint16_t *cv, const std::string &title, const std::string &text, const std::string &hint)
{
  vfd::begin(cv);
  vfd::clear();
  int top = 14;
  if (!title.empty()) {
    vfd::text(title.c_str(), 20, 12, 2, vfd::HOT_INK);
    vfd::rect(20, 36, W - 40, 1, vfd::DIM);
    top = 46;
  }
  degradedLines(text, top, 148, 4);
  if (!hint.empty()) vfd::text(hint.c_str(), 20, 156, 1, vfd::DIM_INK);
}

static void degradedClock(uint16_t *cv, const DateTime &now)
{
  char text[48];
  vfd::begin(cv);
  vfd::clear();
  snprintf(text, sizeof(text), "%02d:%02d", now.hour, now.minute);
  vfd::text(text, 20, 40, 8, vfd::LIT_INK);
  snprintf(text, sizeof(text), "%s %d %s %d", Lang().weekday_long[weekday(now.year, now.month, now.day)], now.day,
           Lang().month_long[now.month - 1], now.year);
  vfd::text(text, 20, 130, 2, vfd::DIM_INK);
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
  SettingsUi_View(v);
  std::string text = v.panel == model::SettingsView::Panel::Value ? v.what + "\n" + v.value + "\n" + v.note
                                                                   : v.lines[0] + "\n" + v.lines[1] + "\n" + v.lines[2] + "\n" + v.lines[3];
  degradedPage(cv, v.panel == model::SettingsView::Panel::Value ? v.rows[v.sel - v.top] : v.title, text, std::string());
}

void Touch349Board::render(const DateTime &now)
{
  if (Gadget_Draws(state.mode) && !nativeMode(state.mode)) {  // a legacy app page (none is left)
    Gadget_Render(now);
    pushCanvas();
    return;
  }
  if (!ui::isOwner()) {  // not the main loop (defensive: HTTP goes through DeviceApi's queue); it redraws next pass
    state.dirty = true;
    return;
  }
  if (renderNative(now)) return;
  // Degraded (no LVGL): a plain page in the legacy kit (transitional, goes with the legacy renderer)
  if (state.mode == Mode::Image) {
    show((const uint16_t *)state.image);
    return;
  }
  if (state.mode == Mode::Info) {
    degradedInfo(canvas_, now);
  } else if (state.mode == Mode::Message) {
    model::MessageView v;
    messageView(v);
    degradedPage(canvas_, v.title, v.text, v.hint);
  } else if (state.mode == Mode::Settings) {
    degradedSettings(canvas_);
  } else {
    degradedClock(canvas_, now);
  }
  pushCanvas();
}

// The pages with a native screen: every page but a legacy app page (Gadget_Render; no app has one now).
bool Touch349Board::nativeMode(Mode m)
{
  return m == Mode::Clock || m == Mode::Timer || m == Mode::Radio || Gadget_IsScene(m) ||
         m == Mode::Weather || m == Mode::Tools || m == Mode::Play ||
         (m == Mode::App && Apps_Native()) || m == Mode::Info || m == Mode::Message || m == Mode::Image ||
         m == Mode::Settings;
}

// The native pages (ui/screens): clock, timer, weather, radio (batch 3a), the scenes (3b), the Tools and Play menus and
// the tools (3c), the games (3d), information, message, pushed image, settings and the forecast (3e). False in Degraded.
bool Touch349Board::renderNative(const DateTime &now)
{
  ui::screens::setTheme(ui::theme::def((ui::theme::Id)theme::current()));
  if (int g = Gadget_Gallery()) {
    if (!ui::screens::gallery(g == 2)) return false;
    ui::showNative(true);
    if (display_on_) ui::commit();
    return true;
  }
  if (!ui::nativeLayer()) return false;
  bool overlays = true;
  if (state.mode == Mode::Info) {
    model::InfoView v;
    infoView(now, v);
    ui::screens::info(v);
  } else if (state.mode == Mode::Message) {
    model::MessageView v;
    messageView(v);
    ui::screens::message(v);
  } else if (state.mode == Mode::Image) {
    ui::screens::image((const uint16_t *)state.image);
    overlays = false;  // a picture as it was sent (the brightness overlay still shows over it)
  } else if (state.mode == Mode::Settings) {
    model::SettingsView v;
    SettingsUi_View(v);
    ui::screens::settings(v);
  } else if (state.mode == Mode::Timer) {
    model::TimerView v;
    Gadget_TimerView(v);
    bool changed = false;
    const uint16_t *art = Gadget_TimerArt(ui::screens::current() != ui::screens::Kind::Timer, changed);
    ui::screens::timer(v, art, changed);
  } else if (state.mode == Mode::Weather) {
    model::WeatherView v;
    Gadget_WeatherView(v);
    if (Gadget_ForecastOn()) {
      ui::screens::forecast(v);
    } else {
      ui::screens::WeatherArt art;
      Gadget_WeatherArt(ui::screens::current() != ui::screens::Kind::Weather, art);
      ui::screens::weather(v, art);
    }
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
  presentNative(overlays);
  return true;
}

// The native screen just built goes to the panel now (also from setup and notices, which block the loop after).
void Touch349Board::presentNative(bool overlays)
{
  ui::showNative(true);
  syncOverlays(overlays);
  if (!display_on_) return;
  if (unfold_next_) hal::backlight::set(lightPct());  // the unfold transition is the bridge's (a frame copy); a native page just lights
  unfold_next_ = false;
  ui::commit();
}

// The overlays (ui/components) follow the board's state; the theme follows the saved legacy theme (same order) until
// the screens own it. A theme switch deletes what uses the old styles first (02 5.5). The volume and banner overlays
// are the native pages' (the legacy pages draw their own).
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
  if (native) Gadget_Overlays(volume, banner);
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
