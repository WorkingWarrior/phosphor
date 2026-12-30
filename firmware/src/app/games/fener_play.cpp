#ifdef BOARD_TOUCH349

#include "fener_play.h"
#include <esp_random.h>
#include <esp_timer.h>
#include "../../core/Prefs.h"
#include "../radio/Radio.h"

namespace app::games::fener_play {
namespace {

Fener game_(esp_random);

// ---------------------------------------------------------------------------------------------------------------------
// Stored: the two hi-scores and the click switch (NVS namespace "play")
// ---------------------------------------------------------------------------------------------------------------------

Prefs prefs;
bool prefs_open = false;
uint16_t saved_hi[2];
bool saved_click = true;

bool openPrefs()
{
  if (!prefs_open) prefs_open = prefs.begin("play", false);
  return prefs_open;
}

// Writes only what the game changed: a new hi-score when a game ends above it, the click switch when it is tapped.
void savePrefs()
{
  for (int g = 0; g < 2; g++) {
    if (game_.hi(g) != saved_hi[g] && openPrefs()) {
      prefs.putUShort(g ? "fener_hiB" : "fener_hiA", game_.hi(g));
      saved_hi[g] = game_.hi(g);
    }
  }
  if (game_.click() != saved_click && openPrefs()) {
    prefs.putBool("fener_tick", game_.click());
    saved_click = game_.click();
  }
}

void playTones()
{
  Fener::Tone t;
  while (game_.takeTone(t)) Radio_Beep(t.hz, t.ms, t.count, t.gap);
}

}  // namespace

int64_t nowMs() { return esp_timer_get_time() / 1000; }

const Fener &game() { return game_; }

void enter()
{
  if (openPrefs()) {
    saved_hi[0] = prefs.getUShort("fener_hiA", 0);
    saved_hi[1] = prefs.getUShort("fener_hiB", 0);
    saved_click = prefs.getBool("fener_tick", true);
  }
  game_.enter(saved_hi[0], saved_hi[1], saved_click);
}

void exit()
{
  game_.exit();
  if (prefs_open) {
    prefs.end();
    prefs_open = false;
  }
}

bool touchDown(int y) { return game_.touchDown(y, nowMs()); }

bool gesture(Fener::Input in, int x, int y)
{
  bool taken = game_.gesture(in, x, y, nowMs());
  savePrefs();
  playTones();
  return taken;
}

bool tick()
{
  bool changed = game_.tick(nowMs());
  savePrefs();
  playTones();
  return changed;
}

}  // namespace app::games::fener_play

#endif
