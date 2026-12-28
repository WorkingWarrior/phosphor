#ifdef BOARD_TOUCH349

#include "blackjack_play.h"
#include <esp_random.h>
#include <esp_timer.h>
#include "../motion/Motion.h"
#include "../radio/Radio.h"

namespace app::games::blackjack_play {
namespace {
Blackjack game_(esp_random);
}  // namespace

Blackjack &game() { return game_; }

int64_t nowMs() { return esp_timer_get_time() / 1000; }

void playTones()
{
  Blackjack::Tone t;
  while (game_.takeTone(t)) Radio_Beep(t.hz, t.ms);
}

void enter()
{
  Motion_TakeKnock();  // forget old knocks
  game_.enter(nowMs());
}

void exit() { game_.exit(); }

bool tick()
{
  int64_t now = nowMs();
  bool changed = false;
  if (Motion_TakeKnock()) {
    game_.knock(now);
    changed = true;
  }
  if (game_.tick(now)) changed = true;
  playTones();
  return changed;
}

}  // namespace app::games::blackjack_play

#endif
