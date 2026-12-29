#ifdef BOARD_TOUCH349

#include "GameRunner.h"
#include <string.h>
#include <esp_timer.h>
#include "../../src/app/games/runner_play.h"
#include "../../src/app/lang/Lang.h"
#include "../../src/core/state.h"
#include "../../src/ui/screens/runner_screen.h"
#include "../../src/ui/screens/screens.h"
#include "../../src/ui/scenes/runner_world.h"
#include "../../src/ui/scenes/surface.h"

// Endless runner. A small courier runs right over a scrolling ground. Touch the TOP half of the screen to jump (the press
// length sets the height: a tap is a hop, a hold goes high), the BOTTOM half to duck and slide for as long as the finger
// stays (at least 0.25 s). Both act on touch-down. Score = metres (5 cells = 1 m). The world's rules live in
// app/games/runner_sim.h (the same file firmware/test/runner_fair_test.cpp runs against a bot), the game around it in
// app/games/runner (host-tested), its clock, stored best score and tones in app/games/runner_play, the texts and the
// world as drawn in model/views, the world's pixels in ui/scenes/runner_world, the screen in ui/screens/runner_screen.
// This file is the menu entry and hands the world's pixels to the screen's pixel surface (02-target-architecture.md 6.2).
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

namespace {

using app::games::Runner;
using Ph = Runner::Phase;
namespace play = app::games::runner_play;

bool world_pending = true, canvas_has_world = false;  // the world moved since it was drawn / the canvas holds it
uint32_t raster_us = 0;

float viewCells() { return (float)surface::W / scenes::runnerScale(); }

// The world: scenery, obstacles, the runner. Everything over it (score, panels, the C64 frame) is the screen's.
void worldDraw()
{
  model::RunnerWorld w;
  model::runnerWorld(play::game(), w);
  scenes::runnerWorldDraw(w);
}

// The world's pixels, called from LVGL's draw (02 6.2). A whole-screen area with the screen's stride (each frame: the
// page invalidates the surface) is the frame buffer itself: the world draws straight into it with no copy. Any other
// area takes the world from the canvas.
void worldRaster(void *, uint16_t *dst, int stride, int x0, int y0, int x1, int y1)
{
  int64_t t0 = esp_timer_get_time();
  uint16_t *cv = surface::pixels();
  if (stride == surface::W && x0 == 0 && y0 == 0 && x1 == surface::W - 1 && y1 == surface::H - 1) {
    surface::set(dst);
    worldDraw();
    surface::set(cv);
    world_pending = canvas_has_world = false;
  } else {
    if (world_pending || !canvas_has_world) worldDraw();
    world_pending = false;
    canvas_has_world = true;
    for (int y = y0; y <= y1; y++) memcpy(dst + (y - y0) * stride, cv + y * surface::W + x0, (x1 - x0 + 1) * sizeof(uint16_t));
  }
  raster_us += (uint32_t)(esp_timer_get_time() - t0);
}

// ---------------------------------------------------------------------------------------------------------------------
// Input and loop
// ---------------------------------------------------------------------------------------------------------------------

void runnerEnter()
{
  play::enter(viewCells());
  world_pending = true;
  canvas_has_world = false;
  state.dirty = true;
}

void runnerExit() { play::exit(); }

// The finger edges, from the touch driver the moment it lands / lifts. In play the upper half jumps and the lower half
// ducks right now; on the title and game-over screens a tap (the gesture below) starts a run.
void runnerTouch(bool down, int, int y) { play::touch(down, y, surface::H); }

// In play the touch is used up at touch-down, so it makes no tap or swipe on release.
bool runnerTouchDown(int, int) { return play::game().touchDown(); }

bool runnerSwipesLocked() { return play::game().swipesLocked(); }

bool runnerGesture(Gesture g, int, int)
{
  Runner::Input in = g == Gesture::Tap ? Runner::Input::Tap
                     : g == Gesture::LongPress ? Runner::Input::Hold
                     : (g == Gesture::SwipeUp || g == Gesture::SwipeDown) ? Runner::Input::SwipeVertical
                                                                          : Runner::Input::Other;
  Ph before = play::game().phase();
  bool taken = play::gesture(in);
  if (play::game().phase() != before) {
    world_pending = true;
    state.dirty = true;
  }
  return taken;
}

bool animatedInSight()
{
  model::RunnerWorld w;
  model::runnerWorld(play::game(), w);
  return scenes::runnerWorldAnimated(w);
}

void runnerTick()
{
  Ph before = play::game().phase();
  if (play::tick(viewCells()) || play::game().phase() != before) world_pending = true;
  // on the game-over screen the flakes keep falling and the flyers in sight keep flapping (at the 80 ms period);
  // the title shows a still world
  if (play::game().phase() == Ph::Dead && animatedInSight()) world_pending = true;
  if (world_pending || play::game().phase() != before) state.dirty = true;
}

uint32_t runnerFrameMs() { return play::game().phase() == Ph::Run ? 1 : 80; }

bool runnerShow()
{
  model::RunnerView v;
  model::runnerView(play::game(), play::nowMs(), world_pending, v);
  return ui::screens::runner(v, { worldRaster, nullptr });
}

// The menu icon: the runner's first frame, every part in one color.
const char *const ICON_RUN[] = { "...####..", "..######.", "..######.", "..######.", "...####..", "##.####..",
                                 ".######.#", "..#####.#", "..#####..", "..##.##..", ".##...##.", "##.....##" };

}  // namespace

const App APP_RUNNER = { "runner", N_("RUNNER"), ICON_RUN, 12, true, true, runnerEnter, runnerExit, runnerGesture, runnerTick, runnerFrameMs,
                         runnerTouchDown, runnerSwipesLocked, runnerTouch, nullptr, runnerShow };

#endif
