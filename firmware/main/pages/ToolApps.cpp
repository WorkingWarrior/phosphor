#ifdef BOARD_TOUCH349

#include "ToolApps.h"
#include "../../src/app/lang/Lang.h"
#include "../../src/app/tools_play.h"
#include "../../src/core/state.h"
#include "../../src/ui/screens/tool_screen.h"

// The five apps of the Tools page: their menu entries and gestures. The rules are app/tools.h's, their use on the
// device (clock, sensor, beeps, NVS, backlight) app/tools_play's, the views model/views', the screens
// ui/screens/tool_screen's.

namespace play = app::tools_play;

static const char *const ICON_LEVEL[] = { "............", "............", "############", "#..........#", "#...####...#", "#..######..#",
                                          "#...####...#", "#..........#", "############", "............", "....#..#....", "............" };
static const char *const ICON_COIN[] = { "...######...", "..#......#..", ".#...##...#.", "#...####...#", "#..##..##..#", "#..#....#..#",
                                         "#..#....#..#", "#..##..##..#", "#...####...#", ".#...##...#.", "..#......#..", "...######..." };
static const char *const ICON_BREATHE[] = { "############", "#..........#", "#.########.#", "#.#......#.#", "#.#.####.#.#", "#.#.#..#.#.#",
                                            "#.#.#..#.#.#", "#.#.####.#.#", "#.#......#.#", "#.########.#", "#..........#", "############" };
static const char *const ICON_SCORE[] = { "############", "#..........#", "#.###...#..#", "#...#..##..#", "#.###...#..#",
                                          "#.#.....#..#", "#.###..###.#", "#..........#", "############" };
static const char *const ICON_LAMP[] = { "...######...", "..########..", ".##########.", ".##########.", ".##########.", ".##########.",
                                         "..########..", "...######...", "....####....", "....#..#....", "....####....", ".....##....." };

// Spirit level
static void levelEnter() { play::levelEnter(); }

static bool levelGesture(Gesture g, int, int)
{
  if (g != Gesture::Tap && g != Gesture::LongPress) return false;
  play::levelZero(g == Gesture::Tap);
  return true;
}

static void levelView(model::ToolView &v) { model::levelView(play::level(), play::rawTilt(), play::nowMs(), v); }

static uint32_t levelFrameMs() { return 60; }

// Coin toss
static void coinEnter() { play::coinEnter(); }

static void coinTick()
{
  if (play::coinTick()) state.dirty = true;
}

static bool coinGesture(Gesture g, int, int)
{
  if (g == Gesture::Tap) {
    if (play::coinFlip()) state.dirty = true;
    return true;
  }
  if (g == Gesture::LongPress) {
    play::coinReset();
    return true;
  }
  return false;
}

static void coinView(model::ToolView &v) { model::coinView(play::coin(), play::nowMs(), v); }

static uint32_t coinFrameMs() { return play::coin().flipping() ? 30 : 0; }

// Box breathing
static void breatheEnter() { play::breatheEnter(); }

static void breatheTick()
{
  if (play::breatheTick()) state.dirty = true;
}

static bool breatheGesture(Gesture g, int, int)
{
  if (g == Gesture::Tap) {
    play::breatheToggle();
    return true;
  }
  if (g == Gesture::LongPress) {
    play::breatheToggleBeep();
    return true;
  }
  return false;
}

static void breatheView(model::ToolView &v) { model::breatheView(play::breathe(), v); }

static uint32_t breatheFrameMs() { return play::breathe().running() ? 40 : 0; }

// Scoreboard
static bool inReset(int x, int y)
{
  using namespace ui::screens;
  return x >= SCORE_KEY_X - 10 && x < SCORE_KEY_X + SCORE_KEY_W + 10 && y < SCORE_KEY_Y + SCORE_KEY_H + 10;
}

static void scoreTick()
{
  if (play::scoreTick()) state.dirty = true;
}

static bool scoreGesture(Gesture g, int x, int y)
{
  int side = x < 320 ? 0 : 1;
  if (g == Gesture::Tap) {
    play::scoreTap(side, inReset(x, y));
    return true;
  }
  if (g == Gesture::LongPress) {
    play::scoreHold(side, inReset(x, y));
    return true;
  }
  return false;
}

static void scoreView(model::ToolView &v) { model::scoreView(play::score(), play::nowMs(), v); }

static uint32_t scoreFrameMs() { return play::score().arming() ? 200 : 0; }

// Lamp
static void lampEnter() { play::lampEnter(); }

static void lampExit() { play::lampExit(); }

static void lampTick()
{
  if (play::lampTick()) state.dirty = true;
}

static bool lampGesture(Gesture g, int, int)
{
  switch (g) {
    case Gesture::Tap: play::lampTap(); return true;
    case Gesture::SwipeUp: play::lampBrighter(); return true;
    case Gesture::SwipeDown: play::lampDimmer(); return true;
    default: return true;
  }
}

static void lampView(model::ToolView &v) { model::lampView(play::lamp(), play::nowMs(), v); }

static uint32_t lampFrameMs() { return play::lamp().rainbow() ? 50 : 0; }

const App APP_LEVEL = { "level", N_("LEVEL"), ICON_LEVEL, 12, false, false, levelEnter, nullptr, levelGesture, nullptr,
                        levelFrameMs, nullptr, nullptr, nullptr, levelView };
const App APP_COIN = { "coin", N_("COIN"), ICON_COIN, 12, false, false, coinEnter, nullptr, coinGesture, coinTick,
                       coinFrameMs, nullptr, nullptr, nullptr, coinView };
const App APP_BREATHE = { "breathe", N_("BREATHE"), ICON_BREATHE, 12, false, false, breatheEnter, nullptr, breatheGesture,
                          breatheTick, breatheFrameMs, nullptr, nullptr, nullptr, breatheView };
const App APP_SCORE = { "score", N_("SCORE"), ICON_SCORE, 9, false, false, nullptr, nullptr, scoreGesture, scoreTick,
                        scoreFrameMs, nullptr, nullptr, nullptr, scoreView };
const App APP_LAMP = { "lamp", N_("LAMP"), ICON_LAMP, 12, false, true, lampEnter, lampExit, lampGesture, lampTick,
                       lampFrameMs, nullptr, nullptr, nullptr, lampView };

#endif
