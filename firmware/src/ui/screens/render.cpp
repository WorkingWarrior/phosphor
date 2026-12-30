#ifdef BOARD_TOUCH349

#include "render.h"

#include <string>

#include "../../model/host.h"
#include "../../model/settings_menu.h"
#include "../components/banner.h"
#include "../components/brightness_overlay.h"
#include "../components/volume_overlay.h"
#include "../runtime/runtime.h"
#include "../scenes/host.h"
#include "../scenes/page_art.h"
#include "../theme/theme_def.h"
#include "degraded.h"
#include "pages.h"
#include "screens.h"

namespace ui::screens {

using model::Page;
using scenes::T;

namespace {

Panel panel = {};
uint16_t *canvas = nullptr;

const theme::ThemeDef &inUse() { return theme::def(theme::inUse()); }

// ---------------------------------------------------------------------------------------------------------------------
// Overlays and presenting
// ---------------------------------------------------------------------------------------------------------------------

// The overlays (ui/components) follow the panel's state, in the theme in use. A theme switch deletes what uses the old
// styles first (02 5.5). The volume and banner overlays are hidden while a Degraded page is up.
void syncOverlays(bool native)
{
  setTheme(inUse());
  int level = panel.level();
  if (level >= 0 && panel.on()) {
    components::brightnessShow(level, panel.levels, panel.level_count, T("BRIGHTNESS"));
  } else {
    components::brightnessHide();
  }
  int volume = -1;
  std::string banner;
  if (native) model::pages::overlays(volume, banner);
  if (volume >= 0) components::volumeShow(*themeDef(), volume, T("VOL"));
  else components::volumeHide();
  if (!banner.empty()) components::bannerShow(*themeDef(), banner.c_str());
  else components::bannerHide();
}

// The native screen just built goes to the panel now (also from setup and notices, which block the loop after).
void presentNative(bool overlays)
{
  syncOverlays(overlays);
  if (!panel.on()) return;
  if (panel.take_unfold()) panel.light();  // the unfold is Degraded's (show()); a native page just lights
  commit();
}

// A finished picture (Degraded): unfolds it after power-on, stays dark while the screen is off.
void show(const uint16_t *landscape)
{
  if (!landscape) return;
  if (!isOwner()) {
    // Not the main loop, which owns LVGL: HTTP handlers reach the board through DeviceApi's queue (core/DeviceApi.h),
    // so nothing should come here. Defensive: draw nothing; the loop redraws the page on its next pass.
    model::host().changed();
    return;
  }
  leave();  // a Degraded page is up
  syncOverlays(false);
  if (!panel.on()) return;
  if (panel.take_unfold()) panel.unfold(landscape);
  present(landscape);
}

// ---------------------------------------------------------------------------------------------------------------------
// Degraded (no LVGL): plain text pages (degraded.h) into the canvas, sent as they are
// ---------------------------------------------------------------------------------------------------------------------

void degradedPage(const std::string &title, const std::string &text, const std::string &hint)
{
  screens::degradedPage(canvas, inUse(), title.c_str(), text.c_str(), hint.c_str());
}

void degradedClock(const model::Time &now)
{
  std::string time, date;
  model::pages::plainClock(now, time, date);
  screens::degradedClock(canvas, inUse(), time.c_str(), date.c_str());
}

void degradedInfo(const model::Time &now)
{
  model::InfoView v;
  model::pages::infoView(now, v);
  std::string text;
  for (int i = 0; i < v.rows; i++) text += v.label[i] + ": " + v.value[i] + "\n";
  degradedPage(v.title, text, v.hint);
}

void degradedSettings()
{
  model::SettingsView v;
  model::settings_menu::view(v);
  std::string text = v.panel == model::SettingsView::Panel::Value ? v.what + "\n" + v.value + "\n" + v.note
                                                                   : v.lines[0] + "\n" + v.lines[1] + "\n" + v.lines[2] + "\n" + v.lines[3];
  degradedPage(v.panel == model::SettingsView::Panel::Value ? v.rows[v.sel - v.top] : v.title, text, std::string());
}

// ---------------------------------------------------------------------------------------------------------------------
// Native pages
// ---------------------------------------------------------------------------------------------------------------------

// The native pages: clock, timer, weather, radio (batch 3a), the scenes (3b), the Tools and Play menus and the tools
// (3c), the games (3d), information, message, pushed image, settings and the forecast (3e). False in Degraded.
bool renderNative(const model::Time &now, const uint16_t *image)
{
  setTheme(inUse());
  if (int g = model::pages::gallery()) {
    if (!gallery(g == 2)) return false;
    if (panel.on()) commit();
    return true;
  }
  if (!nativeLayer()) return false;
  bool overlays = true;
  Page page = model::nav().page;
  if (page == Page::Info) {
    model::InfoView v;
    model::pages::infoView(now, v);
    info(v);
  } else if (page == Page::Message) {
    model::MessageView v;
    model::pages::messageView(v);
    message(v);
  } else if (page == Page::Image) {
    screens::image(image);
    overlays = false;  // a picture as it was sent (the brightness overlay still shows over it)
  } else if (page == Page::Settings) {
    model::SettingsView v;
    model::settings_menu::view(v);
    settings(v);
  } else if (page == Page::Timer) {
    model::TimerView v;
    model::pages::timerView(v);
    bool changed = false;
    const uint16_t *art = scenes::timerArt(current() != Kind::Timer, changed);
    timer(v, art, changed);
  } else if (page == Page::Weather) {
    model::WeatherView v;
    model::pages::weatherView(v);
    if (model::pages::forecastOn()) {
      forecast(v);
    } else {
      WeatherArt art;
      scenes::weatherArt(current() != Kind::Weather, art);
      weather(v, art);
    }
  } else if (page == Page::Tools || page == Page::Play) {
    if (model::apps::count(page) == 0) {  // /page play while no game is listed
      model::nav().page = Page::Clock;
      model::host().changed();
      return true;
    }
    model::MenuView v;
    model::apps::menuView(page, v);
    menu(v);
  } else if (page == Page::App) {
    model::ToolView v;
    if (model::apps::toolView(v)) tool(v);
    else if (!app()) return false;
  } else if (model::pages::isScene(page)) {
    model::SceneView v;
    sceneView(now, v);
    scene(v, sceneArt());
  } else if (page == Page::Radio) {
    model::RadioView v;
    model::pages::radioView(now, v);
    radioStep(v);
    RadioArt art;
    scenes::radioArt(current() != Kind::Radio, art);
    radio(v, art);
  } else {
    model::ClockView v;
    model::pages::clockView(now, v);
    clock(v, scenes::clockArt());
  }
  presentNative(overlays);
  return true;
}

}  // namespace

void beginRender(const Panel &p, uint16_t *cv)
{
  panel = p;
  canvas = cv;
}

void render(const model::Time &now, const uint16_t *image)
{
  if (!isOwner()) {  // not the main loop (defensive: HTTP goes through DeviceApi's queue); it redraws next pass
    model::host().changed();
    return;
  }
  if (renderNative(now, image)) return;
  // Degraded (no LVGL): a plain page (degraded.h) or the pushed image, sent as it is
  Page page = model::nav().page;
  if (page == Page::Image) {
    show(image);
    return;
  }
  if (page == Page::Info) {
    degradedInfo(now);
  } else if (page == Page::Message) {
    model::MessageView v;
    model::pages::messageView(v);
    degradedPage(v.title, v.text, v.hint);
  } else if (page == Page::Settings) {
    degradedSettings();
  } else {
    degradedClock(now);
  }
  show(canvas);
}

// From another task (none today) the page is only marked for a redraw, as show() does.
void showSetup(const char *ap_name)
{
  model::SetupView v;
  model::pages::setupView(ap_name, v);
  if (!isOwner()) {
    model::host().changed();
    return;
  }
  setTheme(inUse());
  if (setup(v)) {
    presentNative(false);
    return;
  }
  std::string text = v.steps[0] + "\n  " + v.network + "\n" + v.steps[1] + "\n" + v.steps[2] + "\n" + v.steps[3];
  degradedPage(v.title, text, v.footer);  // Degraded: the steps without the QR code
  show(canvas);
}

void showNotice(const char *title, const char *line)
{
  if (!isOwner()) {
    model::host().changed();
    return;
  }
  model::NoticeView v;
  v.title = title;
  v.line = line;
  setTheme(inUse());
  if (notice(v)) {
    presentNative(false);
    return;
  }
  degradedPage(std::string(), v.title + "\n" + v.line, std::string());
  show(canvas);
}

}  // namespace ui::screens

#endif
