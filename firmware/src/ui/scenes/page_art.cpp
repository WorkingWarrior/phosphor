#ifdef BOARD_TOUCH349

// The pages' pictures in the machine themes (from Gadget.cpp and GameBlackjack.cpp, GUI refactor stage 4): which
// picture or moving world each theme shows behind a native screen, drawn into the canvas (surface.h).

#include "page_art.h"
#include <cstdio>
#include <esp_timer.h>
#include "../../model/ui_model.h"
#include "look.h"
#include "radio_art.h"
#include "retro_scene.h"
#include "rocket.h"
#include "sky.h"
#include "surface.h"
#include "weather_art.h"

namespace scenes {

namespace {

int64_t nowMs() { return esp_timer_get_time() / 1000; }
Machine machine() { return look().id; }

const char *const POSE_NAMES[] = { "idle", "blink", "talk", "smug", "sad", "shock" };

const char *themeKey()
{
  switch (machine()) {
    case C64: return "c64";
    case AMIGA: return "amiga";
    case ATARI: return "atari";
    default: return "vfd";
  }
}

}  // namespace

const uint16_t *clockArt()
{
  if (machine() == VFD || machine() == C64) return nullptr;
  return RetroWorld_Draw() ? surface::pixels() : nullptr;
}

uint32_t clockFrameMs() { return machine() == C64 ? 50 : 0; }

void radioArt(bool fresh, ui::screens::RadioArt &art)
{
  static uint16_t cells[26 * 32];
  static Machine last_theme = VFD;
  static bool world = false;  // the backdrop is the moving world (no radio picture in the pack)
  art.picture = nullptr;
  if (machine() == AMIGA) {
    art.picture_changed = fresh || last_theme != AMIGA || world;
    if (art.picture_changed) {
      world = !RetroPicture_Draw("radio_amiga");
      if (world && !RetroWorld_Draw()) surface::clear(look().pal.bg);
    }
    art.picture = surface::pixels();
  }
  last_theme = machine();
  model::pages::RadioArtIn in = model::pages::radioArt();
  RadioBeat beat = { in.beat_on, in.bpm, in.phase, in.beats };
  art.companion = radioCompanion(in.slot, in.playing, beat, nowMs(), cells, art.unlit, art.glow_key, art.glow) ? cells : nullptr;
}

void weatherArt(bool fresh, ui::screens::WeatherArt &art)
{
  static uint16_t sky[SKY_ROWS][SKY_COLS];  // the VFD's sky cells (ui/scenes/sky.h)
  model::Sky s;
  bool day;
  model::pages::weatherSky(s, day);
  if (machine() == VFD) {
    skyCells(sky, s, day, (uint32_t)nowMs());
    art.sky = &sky[0][0];
    art.sky_unlit = look().pal.faint;
    art.glow_key[0] = look().pal.lit;
    art.glow_key[1] = look().pal.hot;
    art.glow[0] = look().pal.halo;
    art.glow[1] = look().pal.hoth;
    return;
  }
  art.picture = weatherArt(s, day, fresh, art.picture_changed);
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
    const char *pic = id == C64 ? "timer_c64" : id == AMIGA ? "timer_amiga" : id == ATARI ? "timer_atari" : nullptr;
    if (!pic || !RetroPicture_Draw(pic)) surface::clear(look().pal.bg);
    Rocket_Draw(done, launch);
    last_theme = machine();
    last_done = done;
  }
  return surface::pixels();
}

// The dealer's pose from the asset pack (dealer_<pose>_<theme>); a missing pose falls back to the idle one. No asset
// pack: no dealer.
void dealerArt(int pose, ui::screens::BlackjackArt &a)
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

}  // namespace scenes

#endif
