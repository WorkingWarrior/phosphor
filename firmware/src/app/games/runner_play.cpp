#ifdef BOARD_TOUCH349

#include "runner_play.h"
#include <esp_random.h>
#include <esp_timer.h>
#include "../../core/Prefs.h"
#include "../radio/Radio.h"

namespace app::games::runner_play {
namespace {

Prefs prefs;
bool prefs_open = false;
Runner game_(esp_random);
uint32_t saved_hi = 0;

void openPrefs()
{
  if (prefs_open) return;
  prefs.begin("games", false);
  prefs_open = true;
}

void savePrefs()
{
  if (game_.hi() == saved_hi) return;
  openPrefs();
  prefs.putUInt("run_hi2", game_.hi());  // new key: the old, easier game's scores (rn_hi) do not stand
  saved_hi = game_.hi();
}

void playTones()
{
  Runner::Tone t;
  while (game_.takeTone(t)) Radio_Beep(t.hz, t.ms);
}

}  // namespace

const Runner &game() { return game_; }

int64_t nowMs() { return esp_timer_get_time() / 1000; }

void enter(float view)
{
  openPrefs();
  saved_hi = prefs.getUInt("run_hi2", 0);
  game_.enter(saved_hi, view, nowMs());
}

void exit()
{
  if (prefs_open) {
    prefs.end();
    prefs_open = false;
  }
}

void touch(bool down, int y, int screen_h) { game_.touch(down, y, screen_h); }

bool gesture(Runner::Input in) { return game_.gesture(in, nowMs()); }

bool tick(float view)
{
  bool moved = game_.tick(nowMs(), view);
  savePrefs();
  playTones();
  return moved;
}

}  // namespace app::games::runner_play

#endif
