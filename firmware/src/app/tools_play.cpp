#ifdef BOARD_TOUCH349

#include "tools_play.h"
#include <esp_random.h>
#include <esp_timer.h>
#include "display_policy.h"
#include "../core/Prefs.h"
#include "motion/Motion.h"
#include "radio/Radio.h"

namespace app::tools_play {
namespace {

Prefs tools_prefs;
bool tools_prefs_open = false;

void openPrefs()
{
  if (tools_prefs_open) return;
  tools_prefs.begin("tools", false);
  tools_prefs_open = true;
}

Level level_;
Coin coin_;
Breathe breathe_;
Score score_;
Lamp lamp_;
int lamp_prev_bright = -1;

void breatheBeep()
{
  if (!breathe_.beep() || Radio_Active()) return;
  Radio_Beep(Breathe::toneHz(breathe_.phase()), 45);
}

}  // namespace

int64_t nowMs() { return esp_timer_get_time() / 1000; }

// ---------------------------------------------------------------------------------------------------------------------
// Spirit level (NVS tools/lvx, tools/lvy: the zero, degrees)
// ---------------------------------------------------------------------------------------------------------------------

const Level &level() { return level_; }

Tilt rawTilt()
{
  float gx, gy, gz;
  Motion_Gravity(gx, gy, gz);
  return tiltFromGravity(gx, gy, gz);
}

void levelEnter()
{
  openPrefs();
  level_.load(tools_prefs.getFloat("lvx", 0), tools_prefs.getFloat("lvy", 0));
  level_.enter();
}

void levelZero(bool set)
{
  openPrefs();
  if (set) level_.setZero(rawTilt(), nowMs());
  else level_.clearZero(nowMs());
  tools_prefs.putFloat("lvx", level_.zeroX());
  tools_prefs.putFloat("lvy", level_.zeroY());
  Radio_Beep(set ? 1046 : 523, 50);
}

// ---------------------------------------------------------------------------------------------------------------------
// Coin toss
// ---------------------------------------------------------------------------------------------------------------------

const Coin &coin() { return coin_; }

void coinEnter() { coin_.enter(nowMs()); }

bool coinTick()
{
  if (!coin_.tick(nowMs(), Motion_Shake(), esp_random() & 1)) return false;
  Radio_Beep(coin_.lastFace() ? 660 : 880, 40);
  return true;
}

bool coinFlip() { return coin_.flip(nowMs(), esp_random() & 1); }

void coinReset()
{
  coin_.reset();
  Radio_Beep(523, 50);
}

// ---------------------------------------------------------------------------------------------------------------------
// Box breathing
// ---------------------------------------------------------------------------------------------------------------------

const Breathe &breathe() { return breathe_; }

void breatheEnter() { breathe_.enter(); }

bool breatheTick()
{
  if (!breathe_.tick(nowMs())) return false;
  breatheBeep();
  return true;
}

void breatheToggle()
{
  if (breathe_.toggle(nowMs())) breatheBeep();
}

void breatheToggleBeep()
{
  breathe_.toggleBeep();
  if (breathe_.beep() && !Radio_Active()) Radio_Beep(660, 40);
}

// ---------------------------------------------------------------------------------------------------------------------
// Scoreboard
// ---------------------------------------------------------------------------------------------------------------------

const Score &score() { return score_; }

bool scoreTick() { return score_.tick(nowMs()); }

void scoreTap(int side, bool on_reset)
{
  if (score_.tap(side, on_reset, nowMs()) == Score::Tap::Reset) Radio_Beep(523, 60);
}

void scoreHold(int side, bool on_reset) { score_.hold(side, on_reset); }

// ---------------------------------------------------------------------------------------------------------------------
// Lamp: the backlight through the board (its brightness contract); put back as it was on exit
// ---------------------------------------------------------------------------------------------------------------------

const Lamp &lamp() { return lamp_; }

void lampEnter()
{
  lamp_prev_bright = display::brightness();
  lamp_.enter(nowMs());
}

void lampExit()
{
  if (lamp_prev_bright >= 0) display::setBrightness(lamp_prev_bright, false);
  lamp_prev_bright = -1;
}

bool lampTick() { return lamp_.tick(nowMs()); }

void lampTap() { lamp_.tap(nowMs()); }

void lampBrighter()
{
  int b = display::brightness();
  if (b >= 0) display::setBrightness(Lamp::brighter(b), true);
}

void lampDimmer()
{
  int b = display::brightness();
  if (b >= 0) display::setBrightness(Lamp::dimmer(b), true);
}

}  // namespace app::tools_play

#endif
