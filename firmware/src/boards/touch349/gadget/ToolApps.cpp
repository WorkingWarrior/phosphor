#ifdef BOARD_TOUCH349

#include "ToolApps.h"
#include <stdio.h>
#include <algorithm>
#include <esp_random.h>
#include <esp_timer.h>
#include "../../../app/tools.h"
#include "../../../core/Board.h"
#include "../../../core/Prefs.h"
#include "../../../core/state.h"
#include "../../../ui/screens/tool_screen.h"
#include "../../../app/lang/Lang.h"
#include "../../../app/motion/Motion.h"
#include "../../../app/radio/Radio.h"

// The five apps of the Tools page: the board's side of them. The rules are app/tools.h's, the screens
// ui/screens/tool_screen's; this feeds the rules the time, the motion sensor and the touches, plays their beeps, keeps
// the level's zero in NVS, sets the lamp's backlight through the board, and fills each screen's view.

static int64_t nowMs() { return esp_timer_get_time() / 1000; }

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

// ---------------------------------------------------------------------------------------------------------------------
// Spirit level (NVS tools/lvx, tools/lvy: the zero, degrees)
// ---------------------------------------------------------------------------------------------------------------------

static Prefs tools_prefs;
static bool tools_prefs_open = false;
static void openPrefs()
{
  if (tools_prefs_open) return;
  tools_prefs.begin("tools", false);
  tools_prefs_open = true;
}

static app::Level level;

static app::Tilt rawTilt()
{
  float gx, gy, gz;
  Motion_Gravity(gx, gy, gz);
  return app::tiltFromGravity(gx, gy, gz);
}

static void levelEnter()
{
  openPrefs();
  level.load(tools_prefs.getFloat("lvx", 0), tools_prefs.getFloat("lvy", 0));
  level.enter();
}

static bool levelGesture(Gesture g, int, int)
{
  if (g != Gesture::Tap && g != Gesture::LongPress) return false;
  openPrefs();
  if (g == Gesture::Tap) level.setZero(rawTilt(), nowMs());
  else level.clearZero(nowMs());
  tools_prefs.putFloat("lvx", level.zeroX());
  tools_prefs.putFloat("lvy", level.zeroY());
  Radio_Beep(g == Gesture::Tap ? 1046 : 523, 50);
  return true;
}

static void levelView(model::ToolView &v)
{
  v.kind = model::ToolView::Kind::Level;
  app::Tilt t = level.relative(rawTilt());
  auto &l = v.level;
  l.ax = t.ax;
  l.ay = t.ay;
  l.level = app::Level::isLevel(t);
  l.title = T("SPIRIT LEVEL");
  l.note_hot = level.note(nowMs());
  l.note = l.note_hot ? (level.noteCleared() ? T("ZERO CLEARED") : T("ZERO SET")) : l.level ? TCTX("readout", "LEVEL") : "";
  l.axes = t.flat ? "X / Y" : "X / Z";
}

static uint32_t levelFrameMs() { return 60; }

// ---------------------------------------------------------------------------------------------------------------------
// Coin toss
// ---------------------------------------------------------------------------------------------------------------------

static app::Coin coin;

static void coinEnter() { coin.enter(nowMs()); }

static void coinTick()
{
  if (coin.tick(nowMs(), Motion_Shake(), esp_random() & 1)) {
    Radio_Beep(coin.lastFace() ? 660 : 880, 40);
    state.dirty = true;
  }
}

static bool coinGesture(Gesture g, int, int)
{
  if (g == Gesture::Tap) {
    if (coin.flip(nowMs(), esp_random() & 1)) state.dirty = true;
    return true;
  }
  if (g == Gesture::LongPress) {
    coin.reset();
    Radio_Beep(523, 50);
    return true;
  }
  return false;
}

static void coinView(model::ToolView &v)
{
  v.kind = model::ToolView::Kind::Coin;
  auto &c = v.coin;
  app::Coin::Pose p = coin.pose(nowMs());
  c.c = p.c;
  c.hop = p.hop;
  c.face = p.face;
  c.flipping = coin.flipping();
  c.last = coin.lastFace();
  c.letter = p.face ? T("T") : T("H");
  c.word = c.last < 0 ? T("TAP TO FLIP") : c.last ? T("TAILS") : T("HEADS");
  c.hint = c.last < 0 ? T("OR SHAKE IT") : "";
  char buf[40];
  snprintf(buf, sizeof(buf), "%s %u", T("HEADS"), coin.count(0));
  c.heads = buf;
  snprintf(buf, sizeof(buf), "%s %u", T("TAILS"), coin.count(1));
  c.tails = buf;
}

static uint32_t coinFrameMs() { return coin.flipping() ? 30 : 0; }

// ---------------------------------------------------------------------------------------------------------------------
// Box breathing
// ---------------------------------------------------------------------------------------------------------------------

static app::Breathe breathe;

static void breatheBeep()
{
  if (!breathe.beep() || Radio_Active()) return;
  Radio_Beep(app::Breathe::toneHz(breathe.phase()), 45);
}

static void breatheEnter() { breathe.enter(); }

static void breatheTick()
{
  if (breathe.tick(nowMs())) {
    breatheBeep();
    state.dirty = true;
  }
}

static bool breatheGesture(Gesture g, int, int)
{
  if (g == Gesture::Tap) {
    if (breathe.toggle(nowMs())) breatheBeep();
    return true;
  }
  if (g == Gesture::LongPress) {
    breathe.toggleBeep();
    if (breathe.beep() && !Radio_Active()) Radio_Beep(660, 40);
    return true;
  }
  return false;
}

static void breatheView(model::ToolView &v)
{
  static const char *const PHASES[4] = { N_("BREATHE IN"), N_("HOLD"), N_("BREATHE OUT"), N_("HOLD") };
  v.kind = model::ToolView::Kind::Breathe;
  auto &b = v.breathe;
  b.size = breathe.size(36, 132);
  b.phase = breathe.phase();
  b.fresh = breathe.fresh();
  b.running = breathe.running();
  b.beep = breathe.beep();
  b.head = b.fresh ? T("TAP TO START") : T(PHASES[b.phase]);
  b.sub = T("BOX BREATHING 4-4-4-4");
  b.seconds = std::to_string(breathe.secondsLeft());
  b.paused = b.running ? "" : TCTX("breathe", "PAUSED");
  char buf[24];
  snprintf(buf, sizeof(buf), "%s %d", T("CYCLES"), breathe.cycles());
  b.cycles = buf;
  b.beep_line = b.beep ? T("BEEP ON") : T("BEEP OFF");
}

static uint32_t breatheFrameMs() { return breathe.running() ? 40 : 0; }

// ---------------------------------------------------------------------------------------------------------------------
// Scoreboard
// ---------------------------------------------------------------------------------------------------------------------

static app::Score score;

static bool inReset(int x, int y)
{
  using namespace ui::screens;
  return x >= SCORE_KEY_X - 10 && x < SCORE_KEY_X + SCORE_KEY_W + 10 && y < SCORE_KEY_Y + SCORE_KEY_H + 10;
}

static void scoreTick()
{
  if (score.tick(nowMs())) state.dirty = true;
}

static bool scoreGesture(Gesture g, int x, int y)
{
  int side = x < 320 ? 0 : 1;
  if (g == Gesture::Tap) {
    if (score.tap(side, inReset(x, y), nowMs()) == app::Score::Tap::Reset) Radio_Beep(523, 60);
    return true;
  }
  if (g == Gesture::LongPress) {
    score.hold(side, inReset(x, y));
    return true;
  }
  return false;
}

static void scoreView(model::ToolView &v)
{
  v.kind = model::ToolView::Kind::Score;
  auto &s = v.score;
  s.left = score.points(0);
  s.right = score.points(1);
  s.armed = score.armed(nowMs());
  s.key = s.armed ? T("AGAIN?") : T("RESET");
}

static uint32_t scoreFrameMs() { return score.arming() ? 200 : 0; }

// ---------------------------------------------------------------------------------------------------------------------
// Lamp: the backlight through the board (its brightness contract); put back as it was on exit
// ---------------------------------------------------------------------------------------------------------------------

static const char *const LAMP_NAMES[] = { N_("WARM WHITE"), N_("COOL WHITE"), N_("AMBER"), N_("RED"), N_("GREEN"), N_("BLUE"), N_("RAINBOW") };
static app::Lamp lamp;
static int lamp_prev_bright = -1;

static void lampEnter()
{
  lamp_prev_bright = board().brightness();
  lamp.enter(nowMs());
}

static void lampExit()
{
  if (lamp_prev_bright >= 0) board().setBrightness(lamp_prev_bright, false);
  lamp_prev_bright = -1;
}

static void lampTick()
{
  if (lamp.tick(nowMs())) state.dirty = true;
}

static bool lampGesture(Gesture g, int, int)
{
  int b = board().brightness();
  switch (g) {
    case Gesture::Tap: lamp.tap(nowMs()); return true;
    case Gesture::SwipeUp:
      if (b >= 0) board().setBrightness(app::Lamp::brighter(b), true);
      return true;
    case Gesture::SwipeDown:
      if (b >= 0) board().setBrightness(app::Lamp::dimmer(b), true);
      return true;
    default: return true;
  }
}

static void lampView(model::ToolView &v)
{
  static_assert(sizeof(LAMP_NAMES) / sizeof(LAMP_NAMES[0]) == 7, "a name per lamp color");
  v.kind = model::ToolView::Kind::Lamp;
  auto &l = v.lamp;
  int64_t now = nowMs();
  l.rgb = lamp.rgb(now);
  l.name_shown = lamp.nameShown(now);
  l.dark_ink = lamp.darkInk();
  l.name = T(LAMP_NAMES[lamp.index()]);
}

static uint32_t lampFrameMs() { return lamp.rainbow() ? 50 : 0; }

// ---------------------------------------------------------------------------------------------------------------------

const App APP_LEVEL = { "level", N_("LEVEL"), ICON_LEVEL, 12, false, false, levelEnter, nullptr, nullptr, levelGesture, nullptr,
                        levelFrameMs, nullptr, nullptr, nullptr, levelView };
const App APP_COIN = { "coin", N_("COIN"), ICON_COIN, 12, false, false, coinEnter, nullptr, nullptr, coinGesture, coinTick,
                       coinFrameMs, nullptr, nullptr, nullptr, coinView };
const App APP_BREATHE = { "breathe", N_("BREATHE"), ICON_BREATHE, 12, false, false, breatheEnter, nullptr, nullptr, breatheGesture,
                          breatheTick, breatheFrameMs, nullptr, nullptr, nullptr, breatheView };
const App APP_SCORE = { "score", N_("SCORE"), ICON_SCORE, 9, false, false, nullptr, nullptr, nullptr, scoreGesture, scoreTick,
                        scoreFrameMs, nullptr, nullptr, nullptr, scoreView };
const App APP_LAMP = { "lamp", N_("LAMP"), ICON_LAMP, 12, false, true, lampEnter, lampExit, nullptr, lampGesture, lampTick,
                       lampFrameMs, nullptr, nullptr, nullptr, lampView };

#endif
