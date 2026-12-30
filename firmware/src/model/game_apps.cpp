#ifdef BOARD_TOUCH349

// The Play page's games as menu entries: where a touch lands and what it does, their loop, their views (from
// GameBlackjack.cpp, GameFener.cpp and GameRunner.cpp, GUI refactor stage 4). The screens and the pixels are
// ui/screens' (app_screens.cpp).
//
// Blackjack ("21") against a cartoon dealer: the rules are app/games/blackjack (host-tested), its clock, knocks and
// tones app/games/blackjack_play, the view (and the dealer's lines, translated) views.cpp's blackjackView, the screen
// ui/screens/blackjack_screen.
//
// Fener Bekcisi. A Game & Watch style LCD game: fixed segments, ships walk one position left per tick, the keeper lights
// the lane a ship is about to hit. Original art and names; from Nintendo's games only the genre rules are used. The
// rules are app/games/fener (host-tested; the numbers are in design/fener-bekcisi.md, measured with
// design/fener-bekcisi-mc.py), its clock, stored values and tones app/games/fener_play, the lit segments views.cpp's
// fenerView, the screen ui/screens/fener_screen.
//
// Endless runner. A small courier runs right over a scrolling ground. Touch the TOP half of the screen to jump (the press
// length sets the height: a tap is a hop, a hold goes high), the BOTTOM half to duck and slide for as long as the finger
// stays (at least 0.25 s). Both act on touch-down. Score = metres (5 cells = 1 m). The world's rules live in
// app/games/runner_sim.h (the same file firmware/test/runner_fair_test.cpp runs against a bot), the game around it in
// app/games/runner (host-tested), its clock, stored best score and tones in app/games/runner_play, the texts and the
// world as drawn in views.cpp, the world's pixels in ui/scenes/runner_world, the screen in ui/screens/runner_screen.
//
// World units: everything is in sprite cells, drawn sc pixels per cell (4, the C64 theme 5), so it plays the same in
// every theme.
//   jump: v0 = 82 cells/s, gravity 220 -> 15.3 cells high, 0.75 s in the air. Lifting the finger cuts the climb to
//         46 cells/s, but not before 60 ms: shortest hop 9.3 cells high (air time 0.56 s). Touching the lower half in the
//         air drops fast (120 cells/s) and ducks on landing.
//   duck: the hit box is 5.5 cells high instead of 11 (the sprite 6 instead of 12 rows); held >= 250 ms.
//   speed: 62 cells/s, +0.6 per second of running, at most 104.
//   enemies (unlock distance in m of score, the action they ask for):
//     0    puddle 1.2 high, crate 5.5, jump          150  low bird 2..6.5 (jump), ground bug 3.5 crawls at 18 (jump)
//     200  tall crate 12.5, high jump               300  archer: bow drawn 0.6 s, arrow 80 cells/s on top of the scroll,
//     450  overhead beam from 7.5 up (duck), bug swarm 7..12.5 (duck)      at head height 7.7..9.3 (duck) or foot height
//     600  pit 14..32 wide (jump), hopping bug (high jump or duck under it at the top of a hop)  1.7..3.3 (jump)
//     650  ledge, ground 4.5 higher for 26 cells (jump onto or over it)
//     800  diving wasp down a dotted path to head height (duck), and combos like crate then beam
//   spacing rule: the edge-to-edge gap between two obstacles is at least baseGap seconds of running (0.50 s jump to
//         jump, 0.36 jump to duck, 0.40 duck to jump, 0.32 duck to duck; +0.10..0.22 after a tall crate, hopping bug,
//         ledge, pit), x1.05 for the speed gained while it scrolls in, plus slack that shrinks from 0.50 s to 0.10 s and a
//         random 0.90 s shrinking to 0.30 s over the first 1500 m. Moving enemies wake 104 cells ahead and are placed so
//         they meet the runner where their slot is; the archer's arrow is placed the same way, and it gives the bow 0.6 s
//         plus 0.23..0.47 s of flight. A bot that sees things 250 ms late and ducks or hops as asked survives 5000 m on
//         200 of 200 seeds (also +-70 ms sloppy); one that never acts is dead by 17 m.
//   scenery: every 400 m the sky, ground and backdrop props change (meadow, desert, city at dusk, snow).

#include "ui_model.h"
#include <cstddef>
#include "host.h"
#include "views.h"
#include "../app/games/blackjack_play.h"
#include "../app/games/fener_play.h"
#include "../app/games/runner_play.h"
#include "../app/lang/Lang.h"

namespace model {

// ---------------------------------------------------------------------------------------------------------------------
// Blackjack
// ---------------------------------------------------------------------------------------------------------------------

namespace {

namespace bj = app::games::blackjack_play;
using app::games::Blackjack;

// The tile icon: a card with 21 on it.
const char *const ICON_21[] = { "..########..", ".#........#.", ".#.##..#..#.", ".##..###..#.", ".#...#.#..#.", ".#..#..#..#.",
                                ".#.#...#..#.", ".##....#..#.", ".########.#.", ".#........#.", ".#........#.", "..########.." };

// ui::screens::BlackjackSpot, in its order.
enum class Spot : uint8_t { None, Dealer, Main, Hit, Stand };

void blackjackEnter() { bj::enter(); }

void blackjackExit() { bj::exit(); }

bool blackjackGesture(Gesture g, int x, int y)
{
  using Ph = Blackjack::Phase;
  if (g == Gesture::LongPress) return true;
  // Tap, and an up/down swipe too: a sloppy tap. (Left/right swipes are the framework's: back to the Play menu.)
  if (g != Gesture::Tap && g != Gesture::SwipeUp && g != Gesture::SwipeDown) return false;
  Blackjack &game = bj::game();
  int64_t now = bj::nowMs();
  game.input(now);
  host().changed();
  bool one = game.phase() != Ph::Deal && game.phase() != Ph::Player && game.phase() != Ph::Dealer;
  switch ((Spot)host().blackjack_spot(x, y, one)) {
    case Spot::Dealer: game.poke(now); break;
    case Spot::Main: game.press(now, Blackjack::Button::Main); break;
    case Spot::Hit: game.press(now, Blackjack::Button::Hit); break;
    case Spot::Stand: game.press(now, Blackjack::Button::Stand); break;
    default: break;
  }
  bj::playTones();
  return true;
}

void blackjackTouch(bool down, int, int) { bj::game().touch(down, bj::nowMs()); }

void blackjackTick()
{
  if (bj::tick()) host().changed();
}

uint32_t blackjackFrameMs() { return bj::game().frameMs(bj::nowMs()); }

}  // namespace

const App APP_BLACKJACK = { "blackjack", N_("21"), ICON_21, 12, true, true, blackjackEnter, blackjackExit, blackjackGesture, blackjackTick,
                            blackjackFrameMs, nullptr, nullptr, blackjackTouch, nullptr, AppScreen::Blackjack };

void apps::blackjackView(BlackjackView &v) { model::blackjackView(bj::game(), bj::nowMs(), v); }

// ---------------------------------------------------------------------------------------------------------------------
// Fener Bekcisi
// ---------------------------------------------------------------------------------------------------------------------

namespace {

using app::games::Fener;
namespace fp = app::games::fener_play;

// Menu icon (each '#' is an s x s block)
const char *const ICON_FENER[] = { "............", "...#.##.#...", "....####....", "....#..#....", "....####....", ".....##.....",
                                   "....####....", ".....##.....", "....####....", "...######...", "...#....#...", "..########.." };
template <size_t N> constexpr int rowsOf(const char *const (&)[N]) { return (int)N; }

bool fenerTouchDown(int, int y)
{
  bool taken = fp::touchDown(y);
  if (taken) host().changed();
  return taken;
}

bool fenerSwipesLocked() { return fp::game().swipesLocked(); }

bool fenerGesture(Gesture g, int x, int y)
{
  Fener::Input in = g == Gesture::Tap ? Fener::Input::Tap : g == Gesture::LongPress ? Fener::Input::Hold : Fener::Input::Other;
  bool taken = fp::gesture(in, x, y);
  host().changed();
  return taken;
}

void fenerTick()
{
  if (fp::tick()) host().changed();
}

void fenerEnter()
{
  fp::enter();
  host().changed();
}

void fenerExit() { fp::exit(); }

uint32_t fenerFrameMs() { return 40; }

}  // namespace

const App APP_FENER = { "fener", N_("KEEPER"), ICON_FENER, rowsOf(ICON_FENER), true, true, fenerEnter, fenerExit, fenerGesture, fenerTick,
                        fenerFrameMs, fenerTouchDown, fenerSwipesLocked, nullptr, nullptr, AppScreen::Fener };

void apps::fenerView(FenerView &v) { model::fenerView(fp::game(), fp::nowMs(), v); }

// ---------------------------------------------------------------------------------------------------------------------
// Runner
// ---------------------------------------------------------------------------------------------------------------------

namespace {

using app::games::Runner;
using RPh = Runner::Phase;
namespace rp = app::games::runner_play;

constexpr int SCREEN_W = 640, SCREEN_H = 172;  // the world's view (ui/scenes/surface.h W, H)

bool world_pending = true;  // the world moved since the screen drew it
bool world_restart = false;  // a new run: the screen's copy of the world is stale

float viewCells() { return (float)SCREEN_W / host().runner_scale(); }

void runnerEnter()
{
  rp::enter(viewCells());
  world_pending = true;
  world_restart = true;
  host().changed();
}

void runnerExit() { rp::exit(); }

// The finger edges, from the touch driver the moment it lands / lifts. In play the upper half jumps and the lower half
// ducks right now; on the title and game-over screens a tap (the gesture below) starts a run.
void runnerTouch(bool down, int, int y) { rp::touch(down, y, SCREEN_H); }

// In play the touch is used up at touch-down, so it makes no tap or swipe on release.
bool runnerTouchDown(int, int) { return rp::game().touchDown(); }

bool runnerSwipesLocked() { return rp::game().swipesLocked(); }

bool runnerGesture(Gesture g, int, int)
{
  Runner::Input in = g == Gesture::Tap ? Runner::Input::Tap
                     : g == Gesture::LongPress ? Runner::Input::Hold
                     : (g == Gesture::SwipeUp || g == Gesture::SwipeDown) ? Runner::Input::SwipeVertical
                                                                          : Runner::Input::Other;
  RPh before = rp::game().phase();
  bool taken = rp::gesture(in);
  if (rp::game().phase() != before) {
    world_pending = true;
    host().changed();
  }
  return taken;
}

bool animatedInSight()
{
  RunnerWorld w;
  model::runnerWorld(rp::game(), w);
  return host().runner_animated(w);
}

void runnerTick()
{
  RPh before = rp::game().phase();
  if (rp::tick(viewCells()) || rp::game().phase() != before) world_pending = true;
  // on the game-over screen the flakes keep falling and the flyers in sight keep flapping (at the 80 ms period);
  // the title shows a still world
  if (rp::game().phase() == RPh::Dead && animatedInSight()) world_pending = true;
  if (world_pending || rp::game().phase() != before) host().changed();
}

uint32_t runnerFrameMs() { return rp::game().phase() == RPh::Run ? 1 : 80; }

// The menu icon: the runner's first frame, every part in one color.
const char *const ICON_RUN[] = { "...####..", "..######.", "..######.", "..######.", "...####..", "##.####..",
                                 ".######.#", "..#####.#", "..#####..", "..##.##..", ".##...##.", "##.....##" };

}  // namespace

const App APP_RUNNER = { "runner", N_("RUNNER"), ICON_RUN, 12, true, true, runnerEnter, runnerExit, runnerGesture, runnerTick, runnerFrameMs,
                         runnerTouchDown, runnerSwipesLocked, runnerTouch, nullptr, AppScreen::Runner };

void apps::runnerView(RunnerView &v) { model::runnerView(rp::game(), rp::nowMs(), world_pending, v); }
void apps::runnerWorld(RunnerWorld &w) { model::runnerWorld(rp::game(), w); }
bool apps::runnerWorldPending() { return world_pending; }
void apps::runnerWorldDrawn() { world_pending = false; }
bool apps::takeRunnerRestart()
{
  bool r = world_restart;
  world_restart = false;
  return r;
}

}  // namespace model

#endif
