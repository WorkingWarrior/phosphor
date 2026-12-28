#include "screens.h"

#include "sdkconfig.h"

#include "clock_screen.h"
#include "gallery.h"
#include "menu_screen.h"
#include "radio_screen.h"
#include "scene_screen.h"
#include "settings_screen.h"
#include "system_screen.h"
#include "timer_screen.h"
#include "tool_screen.h"
#include "weather_screen.h"
#include "../components/banner.h"
#include "../components/brightness_overlay.h"
#include "../components/volume_overlay.h"
#include "../runtime/runtime.h"
#include "../theme/styles.h"

namespace ui::screens {

namespace {
Kind kind_ = Kind::None;
const theme::ThemeDef *theme_ = nullptr;  // the theme the screens are built for (setTheme)
ClockScreen *clock_ = nullptr;
TimerScreen *timer_ = nullptr;
WeatherScreen *weather_ = nullptr;
ForecastScreen *forecast_ = nullptr;
RadioScreen *radio_ = nullptr;
SceneScreen *scene_ = nullptr;
MenuScreen *menu_ = nullptr;
ToolScreen *tool_ = nullptr;
BlackjackScreen *blackjack_ = nullptr;
FenerScreen *fener_ = nullptr;
RunnerScreen *runner_ = nullptr;
SystemScreen *system_ = nullptr;
SettingsScreen *settings_ = nullptr;
lv_obj_t *gallery_ = nullptr;
}  // namespace

void leave()
{
  if (clock_) {
    clockDelete(clock_);
    clock_ = nullptr;
  }
  if (timer_) {
    timerDelete(timer_);
    timer_ = nullptr;
  }
  if (weather_) {
    weatherDelete(weather_);
    weather_ = nullptr;
  }
  if (forecast_) {
    forecastDelete(forecast_);
    forecast_ = nullptr;
  }
  if (radio_) {
    radioDelete(radio_);
    radio_ = nullptr;
  }
  if (scene_) {
    sceneDelete(scene_);
    scene_ = nullptr;
  }
  if (menu_) {
    menuDelete(menu_);
    menu_ = nullptr;
  }
  if (tool_) {
    toolDelete(tool_);
    tool_ = nullptr;
  }
  if (blackjack_) {
    blackjackDelete(blackjack_);
    blackjack_ = nullptr;
  }
  if (fener_) {
    fenerDelete(fener_);
    fener_ = nullptr;
  }
  if (runner_) {
    runnerDelete(runner_);
    runner_ = nullptr;
  }
  if (system_) {
    systemDelete(system_);
    system_ = nullptr;
  }
  if (settings_) {
    settingsDelete(settings_);
    settings_ = nullptr;
  }
  if (gallery_) {
    lv_obj_delete(gallery_);
    gallery_ = nullptr;
  }
  kind_ = Kind::None;
}

void setTheme(const theme::ThemeDef &t)
{
  if (&t == theme_) return;
  leave();
  components::brightnessHide();
  components::volumeHide();
  components::bannerHide();
  theme::apply(t);
  theme_ = &t;
}

const theme::ThemeDef *themeDef() { return theme_; }

bool clock(const model::ClockView &v, const uint16_t *art)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (kind_ != Kind::Clock) {
    leave();
    clock_ = clockCreate(layer, *theme_);
    kind_ = Kind::Clock;
  }
  clockUpdate(clock_, v, art);
  return true;
}

bool timer(const model::TimerView &v, const uint16_t *art, bool art_changed)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (kind_ != Kind::Timer) {
    leave();
    timer_ = timerCreate(layer, *theme_);
    kind_ = Kind::Timer;
  }
  timerUpdate(timer_, v, art, art_changed);
  return true;
}

bool weather(const model::WeatherView &v, const WeatherArt &art)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (kind_ != Kind::Weather) {
    leave();
    weather_ = weatherCreate(layer, *theme_);
    kind_ = Kind::Weather;
  }
  weatherUpdate(weather_, v, art);
  return true;
}

bool forecast(const model::WeatherView &v)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (kind_ != Kind::Forecast) {
    leave();
    forecast_ = forecastCreate(layer, *theme_);
    kind_ = Kind::Forecast;
  }
  forecastUpdate(forecast_, v);
  return true;
}

bool radio(const model::RadioView &v, const RadioArt &art)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (kind_ != Kind::Radio || !radioFits(radio_, v)) {
    leave();
    radio_ = radioCreate(layer, *theme_, v);
    kind_ = Kind::Radio;
  }
  radioUpdate(radio_, v, art);
  return true;
}

bool scene(const model::SceneView &v, const SceneArt &art)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (kind_ != Kind::Scene) {
    leave();
    scene_ = sceneCreate(layer, *theme_, art);
    kind_ = Kind::Scene;
  }
  sceneUpdate(scene_, v);
  return true;
}

bool menu(const model::MenuView &v)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (kind_ != Kind::Menu || !menuFits(menu_, v)) {
    leave();
    menu_ = menuCreate(layer, *theme_, v);
    kind_ = Kind::Menu;
  }
  return true;
}

bool tool(const model::ToolView &v)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (kind_ != Kind::Tool || toolKind(tool_) != v.kind) {
    leave();
    tool_ = toolCreate(layer, *theme_, v.kind);
    kind_ = Kind::Tool;
  }
  toolUpdate(tool_, v);
  return true;
}

bool blackjack(const model::BlackjackView &v, const BlackjackArt &art)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (kind_ != Kind::Blackjack) {
    leave();
    blackjack_ = blackjackCreate(layer, *theme_);
    kind_ = Kind::Blackjack;
  }
  blackjackUpdate(blackjack_, v, art);
  return true;
}

bool fener(const model::FenerView &v, const FenerArt &art)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (kind_ != Kind::Fener) {
    leave();
    fener_ = fenerCreate(layer, art);
    kind_ = Kind::Fener;
  }
  fenerUpdate(fener_, v);
  return true;
}

bool runner(const model::RunnerView &v, const RunnerArt &art)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (kind_ != Kind::Runner) {
    leave();
    runner_ = runnerCreate(layer, *theme_, art);
    kind_ = Kind::Runner;
  }
  runnerUpdate(runner_, v);
  return true;
}

namespace {
// The system page up, or nullptr when another screen (or another system page) is up.
SystemScreen *systemUp(SystemKind k) { return kind_ == Kind::System && systemKind(system_) == k ? system_ : nullptr; }
void systemShow(SystemScreen *s)  // after leave(): one screen at a time
{
  system_ = s;
  kind_ = Kind::System;
}
}  // namespace

bool info(const model::InfoView &v)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (!systemUp(SystemKind::Info)) {
    leave();
    systemShow(infoCreate(layer, *theme_));
  }
  infoUpdate(system_, v);
  return true;
}

bool message(const model::MessageView &v)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (!systemShows(systemUp(SystemKind::Message), v)) {
    leave();
    systemShow(messageCreate(layer, *theme_, v));
  }
  messageUpdate(system_, v);
  return true;
}

bool notice(const model::NoticeView &v)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (!systemShows(systemUp(SystemKind::Notice), v)) {
    leave();
    systemShow(noticeCreate(layer, *theme_, v));
  }
  return true;
}

bool setup(const model::SetupView &v)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (!systemShows(systemUp(SystemKind::Setup), v)) {
    leave();
    systemShow(setupCreate(layer, *theme_, v));
  }
  return true;
}

bool image(const uint16_t *px)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (!systemUp(SystemKind::Image)) {
    leave();
    systemShow(imageCreate(layer));
  }
  imageUpdate(system_, px);
  return true;
}

bool settings(const model::SettingsView &v)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (kind_ != Kind::Settings) {
    leave();
    settings_ = settingsCreate(layer, *theme_);
    kind_ = Kind::Settings;
  }
  settingsUpdate(settings_, v);
  return true;
}

bool gallery(bool overlays)
{
#if CONFIG_PHOSPHOR_UI_GALLERY
  lv_obj_t *layer = nativeLayer();
  if (!layer || !theme_) return false;
  if (kind_ != Kind::Gallery) {
    leave();
    gallery_ = galleryCreate(layer, *theme_);
    kind_ = Kind::Gallery;
  }
  if (overlays) {
    components::volumeShow(*theme_, 70, "VOL");
    components::bannerShow(*theme_, "GALLERY BANNER");
  } else {
    components::volumeHide();
    components::bannerHide();
  }
  return true;
#else
  (void)overlays;
  return false;
#endif
}

Kind current() { return kind_; }

}  // namespace ui::screens
