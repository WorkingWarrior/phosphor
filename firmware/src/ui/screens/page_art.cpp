#ifdef BOARD_TOUCH349

#include "page_art.h"
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <string>
#include <esp_timer.h>
#include "../../model/host.h"
#include "../scenes/fireplace.h"
#include "../scenes/fishtank.h"
#include "../scenes/hourglass.h"
#include "../scenes/lava.h"
#include "../scenes/look.h"
#include "../scenes/px.h"
#include "../scenes/radio_art.h"
#include "../scenes/retro_scene.h"
#include "../scenes/rocket.h"
#include "../scenes/runner_world.h"
#include "../scenes/seaside.h"
#include "../scenes/sky.h"
#include "../scenes/snowglobe.h"
#include "../scenes/study.h"
#include "../scenes/surface.h"
#include "../scenes/wave.h"
#include "../scenes/weather_art.h"
#include "menu_screen.h"
#include "screens.h"
#include "settings_screen.h"
#include "tool_screen.h"

namespace ui::screens {

using model::Page;

namespace {

int64_t nowMs() { return esp_timer_get_time() / 1000; }
scenes::Machine machine() { return scenes::look().id; }

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Clock, radio, weather, timer
// ---------------------------------------------------------------------------------------------------------------------

const uint16_t *clockArt()
{
  if (machine() == scenes::VFD || machine() == scenes::C64) return nullptr;
  return RetroWorld_Draw() ? surface::pixels() : nullptr;
}

uint32_t clockFrameMs() { return machine() == scenes::C64 ? 50 : 0; }

void radioStep(model::RadioView &v)
{
  model::pages::RadioEqIn in;
  model::pages::radioEq(in);
  scenes::radioSpectrum(in.bands, v.level, v.peak);
  if (in.vu) scenes::radioVu(in.rms, v.needle);
  else scenes::radioNeedles(v.needle);
}

void radioArt(bool fresh, RadioArt &art)
{
  static uint16_t cells[26 * 32];
  static scenes::Machine last_theme = scenes::VFD;
  static bool world = false;  // the backdrop is the moving world (no radio picture in the pack)
  art.picture = nullptr;
  if (machine() == scenes::AMIGA) {
    art.picture_changed = fresh || last_theme != scenes::AMIGA || world;
    if (art.picture_changed) {
      world = !RetroPicture_Draw("radio_amiga");
      if (world && !RetroWorld_Draw()) surface::clear(scenes::look().pal.bg);
    }
    art.picture = surface::pixels();
  }
  last_theme = machine();
  model::pages::RadioArtIn in = model::pages::radioArt();
  scenes::RadioBeat beat = { in.beat_on, in.bpm, in.phase, in.beats };
  art.companion = scenes::radioCompanion(in.slot, in.playing, beat, nowMs(), cells, art.unlit, art.glow_key, art.glow) ? cells : nullptr;
}

void weatherArt(bool fresh, WeatherArt &art)
{
  static uint16_t sky[scenes::SKY_ROWS][scenes::SKY_COLS];  // the VFD's sky cells (ui/scenes/sky.h)
  model::Sky s;
  bool day;
  model::pages::weatherSky(s, day);
  if (machine() == scenes::VFD) {
    scenes::skyCells(sky, s, day, (uint32_t)nowMs());
    art.sky = &sky[0][0];
    art.sky_unlit = scenes::look().pal.faint;
    art.glow_key[0] = scenes::look().pal.lit;
    art.glow_key[1] = scenes::look().pal.hot;
    art.glow[0] = scenes::look().pal.halo;
    art.glow[1] = scenes::look().pal.hoth;
    return;
  }
  art.picture = scenes::weatherArt(s, day, fresh, art.picture_changed);
}

const uint16_t *timerArt(bool fresh, bool &changed)
{
  static int last_theme = -1;
  static bool last_done = false;
  uint32_t launch;
  bool done = model::pages::timerDone(launch);
  bool launching = done && launch < 4000;
  changed = fresh || machine() != last_theme || done != last_done || launching;
  if (changed) {
    auto id = machine();
    const char *pic = id == scenes::C64 ? "timer_c64" : id == scenes::AMIGA ? "timer_amiga" : id == scenes::ATARI ? "timer_atari" : nullptr;
    if (!pic || !RetroPicture_Draw(pic)) surface::clear(scenes::look().pal.bg);
    Rocket_Draw(done, launch);
    last_theme = machine();
    last_done = done;
  }
  return surface::pixels();
}

// ---------------------------------------------------------------------------------------------------------------------
// Scenes
// ---------------------------------------------------------------------------------------------------------------------

namespace {

// One frame of the current scene, simulation and drawing, into the canvas (whatever buffer surface::pixels() is).
model::Time scene_now;
bool scene_pending = false, canvas_has_scene = false;
uint32_t scene_raster_us = 0;

void sceneDraw()
{
  px::cornerReset();
  std::string corner = model::pages::sceneCorner(scene_now);
  switch (model::nav().page) {
    case Page::Aquarium: Fishtank_Draw(corner.c_str()); break;
    case Page::Snow: Snowglobe_Draw(corner.c_str()); break;
    case Page::Fire: Fireplace_Draw(corner.c_str()); break;
    case Page::Sea: Seaside_Draw(corner.c_str()); break;
    case Page::Study: Study_Draw(corner.c_str()); break;
    case Page::Wave: Wave_Draw(corner.c_str()); break;
    case Page::Lava: Lava_Draw(""); break;
    case Page::Hourglass: Hourglass_Draw(""); break;
    default: break;
  }
}

// The scene page's pixels, called from LVGL's draw (02 6.2). A whole-screen area with the screen's stride (each frame:
// the page invalidates the surface) is the frame buffer itself: the scene draws straight into it, as it drew into the
// canvas, with no copy. Any other area takes the frame from the canvas.
void sceneRaster(void *, uint16_t *dst, int stride, int x0, int y0, int x1, int y1)
{
  int64_t t0 = esp_timer_get_time();
  uint16_t *cv = surface::pixels();
  if (scene_pending && stride == surface::W && x0 == 0 && y0 == 0 && x1 == surface::W - 1 && y1 == surface::H - 1) {
    surface::set(dst);
    sceneDraw();
    surface::set(cv);
    scene_pending = canvas_has_scene = false;
  } else {
    if (scene_pending || !canvas_has_scene) sceneDraw();
    scene_pending = false;
    canvas_has_scene = true;
    for (int y = y0; y <= y1; y++)
      memcpy(dst + (y - y0) * stride, cv + y * surface::W + x0, (x1 - x0 + 1) * sizeof(uint16_t));
  }
  scene_raster_us += (uint32_t)(esp_timer_get_time() - t0);
}

}  // namespace

void sceneView(const model::Time &now, model::SceneView &v)
{
  // The frame itself is drawn in the page's refresh (sceneRaster); the corner text is the last frame's, which the
  // scenes set as they draw (the same minute but at the turn of one).
  scene_now = now;
  scene_pending = true;
  const px::Corner &c = px::cornerNow();
  v.corner = c.text;
  v.corner_y = c.y;
  v.corner_ink = ((c.ink >> 11) & 31) * 255 / 31 << 16 | ((c.ink >> 5) & 63) * 255 / 63 << 8 | (c.ink & 31) * 255 / 31;
  v.frame = model::nav().page != Page::Hourglass;
}

SceneArt sceneArt() { return { sceneRaster, nullptr }; }

uint32_t takeSceneUs()
{
  uint32_t us = scene_raster_us;
  scene_raster_us = 0;
  return us;
}

void sceneTap(Page page, int x, int y)
{
  switch (page) {
    case Page::Aquarium: Fishtank_Feed(x); break;
    case Page::Snow: Snowglobe_Tap(x, y); break;
    case Page::Fire: Fireplace_Tap(x, y); break;
    case Page::Sea: Seaside_Tap(x, y); break;
    case Page::Study: Study_Tap(); break;
    case Page::Wave: Wave_Tap(x); break;
    case Page::Lava: Lava_Tap(); break;
    case Page::Hourglass: Hourglass_Tap(); break;
    default: break;
  }
}

void sceneHold(Page page)
{
  switch (page) {
    case Page::Study: Study_Reset(); break;
    case Page::Hourglass: Hourglass_Reset(); break;
    case Page::Snow: Snowglobe_Hold(); break;
    case Page::Aquarium: Fishtank_Hold(); break;
    case Page::Fire: Fireplace_Hold(); break;
    case Page::Sea: Seaside_Hold(); break;
    case Page::Wave: Wave_Hold(); break;
    default: break;
  }
}

void sceneTick() { Study_Tick(); }

void snow(const char *what)
{
  if (!strcmp(what, "globe")) Snowglobe_Hold();
  else Snowglobe_Show(what);
}

// ---------------------------------------------------------------------------------------------------------------------
// Apps
// ---------------------------------------------------------------------------------------------------------------------

namespace {

const char *const POSE_NAMES[] = { "idle", "blink", "talk", "smug", "sad", "shock" };

const char *themeKey()
{
  switch (machine()) {
    case scenes::C64: return "c64";
    case scenes::AMIGA: return "amiga";
    case scenes::ATARI: return "atari";
    default: return "vfd";
  }
}

// The dealer's pose from the asset pack (dealer_<pose>_<theme>); a missing pose falls back to the idle one. No asset
// pack: no dealer.
void dealerArt(int pose, BlackjackArt &a)
{
  char name[24];
  snprintf(name, sizeof(name), "dealer_%s_%s", POSE_NAMES[pose], themeKey());
  const RetroSprite *sp = RetroSprite_Get(name);
  if (!sp) {
    snprintf(name, sizeof(name), "dealer_idle_%s", themeKey());
    sp = RetroSprite_Get(name);
  }
  a.id = pose;
  if (!sp) return;
  a.pal = sp->pal;
  a.idx = sp->idx;
  a.w = sp->w;
  a.h = sp->h;
  a.sx = sp->sx;
  a.sy = sp->sy;
  a.keyed = sp->keyed;
}

// The runner's world, drawn the same way as a scene (see sceneRaster).
bool canvas_has_world = false;

void worldDraw()
{
  model::RunnerWorld w;
  model::apps::runnerWorld(w);
  scenes::runnerWorldDraw(w);
}

void worldRaster(void *, uint16_t *dst, int stride, int x0, int y0, int x1, int y1)
{
  uint16_t *cv = surface::pixels();
  if (model::apps::takeRunnerRestart()) canvas_has_world = false;
  if (stride == surface::W && x0 == 0 && y0 == 0 && x1 == surface::W - 1 && y1 == surface::H - 1) {
    surface::set(dst);
    worldDraw();
    surface::set(cv);
    model::apps::runnerWorldDrawn();
    canvas_has_world = false;
  } else {
    if (model::apps::runnerWorldPending() || !canvas_has_world) worldDraw();
    model::apps::runnerWorldDrawn();
    canvas_has_world = true;
    for (int y = y0; y <= y1; y++) memcpy(dst + (y - y0) * stride, cv + y * surface::W + x0, (x1 - x0 + 1) * sizeof(uint16_t));
  }
}

}  // namespace

bool app()
{
  switch (model::apps::screen()) {
    case model::AppScreen::Blackjack: {
      model::BlackjackView v;
      model::apps::blackjackView(v);
      BlackjackArt a;
      dealerArt(v.pose, a);
      return blackjack(v, a);
    }
    case model::AppScreen::Fener: {
      model::FenerView v;
      model::apps::fenerView(v);
      return fener(v);
    }
    case model::AppScreen::Runner: {
      model::RunnerView v;
      model::apps::runnerView(v);
      return runner(v, { worldRaster, nullptr });
    }
    case model::AppScreen::Tool: break;
  }
  return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Geometry
// ---------------------------------------------------------------------------------------------------------------------

void settingsGeometry(int &list_right, int &row_y, int &row_h, int &panel_mid, int &zone_l, int &zone_r)
{
  SettingsGeometry g = settingsLayout();
  list_right = g.list_right;
  row_y = g.row_y;
  row_h = g.row_h;
  panel_mid = g.panel_mid;
  zone_l = g.zone_l;
  zone_r = g.zone_r;
}

int menuTile(int n, int x)
{
  int x0, w;
  tileSpan(0, n, x0, w);
  if (x < x0 - TILE_EDGE) return -1;
  return std::clamp((x - x0 + TILE_GAP / 2) / (w + TILE_GAP), 0, n - 1);
}

bool scoreResetKey(int x, int y)
{
  return x >= SCORE_KEY_X - 10 && x < SCORE_KEY_X + SCORE_KEY_W + 10 && y < SCORE_KEY_Y + SCORE_KEY_H + 10;
}

uint8_t blackjackSpotId(int x, int y, bool one_button) { return (uint8_t)blackjackSpot(x, y, one_button); }

int runnerScale() { return scenes::runnerScale(); }

bool runnerAnimated(const model::RunnerWorld &w) { return scenes::runnerWorldAnimated(w); }

}  // namespace ui::screens

#endif
