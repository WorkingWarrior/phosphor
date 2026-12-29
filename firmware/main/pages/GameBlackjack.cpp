#ifdef BOARD_TOUCH349

#include "GameBlackjack.h"
#include <stdio.h>
#include "../../src/app/games/blackjack_play.h"
#include "../../src/app/lang/Lang.h"
#include "../../src/core/state.h"
#include "../../src/ui/screens/blackjack_screen.h"
#include "../../src/ui/screens/screens.h"
#include "../../src/ui/scenes/retro_scene.h"
#include "Theme.h"

// Blackjack ("21") against a cartoon dealer: the rules are app/games/blackjack (host-tested), its clock, knocks and
// tones app/games/blackjack_play, the view (and the dealer's lines, translated) model/views' blackjackView, the screen
// ui/screens/blackjack_screen. This is the menu entry, where a tap lands, and the dealer's sprites from the asset pack
// (dealer_<pose>_<theme>).

namespace {

using app::games::Blackjack;
using Ph = Blackjack::Phase;
namespace play = app::games::blackjack_play;

// The tile icon: a card with 21 on it.
const char *const ICON_21[] = { "..########..", ".#........#.", ".#.##..#..#.", ".##..###..#.", ".#...#.#..#.", ".#..#..#..#.",
                                ".#.#...#..#.", ".##....#..#.", ".########.#.", ".#........#.", ".#........#.", "..########.." };

const char *const POSE_NAMES[(int)Blackjack::Pose::Count] = { "idle", "blink", "talk", "smug", "sad", "shock" };

const char *themeKey()
{
  switch (theme::current()) {
    case theme::C64: return "c64";
    case theme::AMIGA: return "amiga";
    case theme::ATARI: return "atari";
    default: return "vfd";
  }
}

// The pose's sprite from the asset pack; a missing pose falls back to the idle one. No asset pack: no dealer.
void art(int pose, ui::screens::BlackjackArt &a)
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

void blackjackEnter() { play::enter(); }

void blackjackExit() { play::exit(); }

bool blackjackGesture(Gesture g, int x, int y)
{
  if (g == Gesture::LongPress) return true;
  // Tap, and an up/down swipe too: a sloppy tap. (Left/right swipes are the framework's: back to the Play menu.)
  if (g != Gesture::Tap && g != Gesture::SwipeUp && g != Gesture::SwipeDown) return false;
  Blackjack &game = play::game();
  int64_t now = play::nowMs();
  game.input(now);
  state.dirty = true;
  bool one = game.phase() != Ph::Deal && game.phase() != Ph::Player && game.phase() != Ph::Dealer;
  switch (ui::screens::blackjackSpot(x, y, one)) {
    case ui::screens::BlackjackSpot::Dealer: game.poke(now); break;
    case ui::screens::BlackjackSpot::Main: game.press(now, Blackjack::Button::Main); break;
    case ui::screens::BlackjackSpot::Hit: game.press(now, Blackjack::Button::Hit); break;
    case ui::screens::BlackjackSpot::Stand: game.press(now, Blackjack::Button::Stand); break;
    default: break;
  }
  play::playTones();
  return true;
}

void blackjackTouch(bool down, int, int) { play::game().touch(down, play::nowMs()); }

void blackjackTick()
{
  if (play::tick()) state.dirty = true;
}

uint32_t blackjackFrameMs() { return play::game().frameMs(play::nowMs()); }

bool blackjackShow()
{
  model::BlackjackView v;
  model::blackjackView(play::game(), play::nowMs(), v);
  ui::screens::BlackjackArt a;
  art(v.pose, a);
  return ui::screens::blackjack(v, a);
}

}  // namespace

const App APP_BLACKJACK = { "blackjack", N_("21"), ICON_21, 12, true, true, blackjackEnter, blackjackExit, blackjackGesture, blackjackTick,
                            blackjackFrameMs, nullptr, nullptr, blackjackTouch, nullptr, blackjackShow };

#endif
