#ifdef BOARD_TOUCH349

#include "GameFener.h"
#include <stddef.h>
#include "../../src/app/games/fener_play.h"
#include "../../src/app/lang/Lang.h"
#include "../../src/core/state.h"
#include "../../src/ui/screens/screens.h"

// Fener Bekcisi. A Game & Watch style LCD game: fixed segments, ships walk one position left per tick, the keeper lights
// the lane a ship is about to hit. Original art and names; from Nintendo's games only the genre rules are used. The
// rules are app/games/fener (host-tested; the numbers are in design/fener-bekcisi.md, measured with
// design/fener-bekcisi-mc.py), its clock, stored values and tones app/games/fener_play, the lit segments
// model/views' fenerView, the screen ui/screens/fener_screen. This is the menu entry.

namespace {

using app::games::Fener;
namespace play = app::games::fener_play;

// Menu icon (each '#' is an s x s block)
const char *const ICON[] = { "............", "...#.##.#...", "....####....", "....#..#....", "....####....", ".....##.....",
                             "....####....", ".....##.....", "....####....", "...######...", "...#....#...", "..########.." };
template <size_t N> constexpr int rowsOf(const char *const (&)[N]) { return (int)N; }

bool fenerTouchDown(int, int y)
{
  bool taken = play::touchDown(y);
  if (taken) state.dirty = true;
  return taken;
}

bool fenerSwipesLocked() { return play::game().swipesLocked(); }

bool fenerGesture(Gesture g, int x, int y)
{
  Fener::Input in = g == Gesture::Tap ? Fener::Input::Tap : g == Gesture::LongPress ? Fener::Input::Hold : Fener::Input::Other;
  bool taken = play::gesture(in, x, y);
  state.dirty = true;
  return taken;
}

void fenerTick()
{
  if (play::tick()) state.dirty = true;
}

void fenerEnter()
{
  play::enter();
  state.dirty = true;
}

void fenerExit() { play::exit(); }

uint32_t fenerFrameMs() { return 40; }

bool fenerShow()
{
  model::FenerView v;
  model::fenerView(play::game(), play::nowMs(), v);
  return ui::screens::fener(v);
}

}  // namespace

const App APP_FENER = { "fener", N_("KEEPER"), ICON, rowsOf(ICON), true, true, fenerEnter, fenerExit, fenerGesture, fenerTick,
                        fenerFrameMs, fenerTouchDown, fenerSwipesLocked, nullptr, nullptr, fenerShow };

#endif
