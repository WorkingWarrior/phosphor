#pragma once

// The five tools of the Tools page as used on the device: the rules (app/tools.h) fed with the clock, the motion
// sensor and the random source, their beeps on the speaker, the level's zero in NVS (namespace "tools": lvx, lvy) and
// the lamp's backlight through the board. The views are model/views' toolView functions, the screens
// ui/screens/tool_screen. Calls that return bool: true = the picture changed. Runs in the UI task.

#include <cstdint>
#include "tools.h"

namespace app::tools_play {

int64_t nowMs();  // the tools' clock (monotonic ms)

const Level &level();
Tilt rawTilt();             // the motion sensor's tilt, before the zero
void levelEnter();          // loads the zero
void levelZero(bool set);   // set: here is level; else clear the zero; saved, beeps

const Coin &coin();
void coinEnter();
bool coinTick();            // a shake may flip it
bool coinFlip();
void coinReset();

const Breathe &breathe();
void breatheEnter();
bool breatheTick();
void breatheToggle();       // start / pause
void breatheToggleBeep();

const Score &score();
bool scoreTick();
void scoreTap(int side, bool on_reset);
void scoreHold(int side, bool on_reset);

const Lamp &lamp();
void lampEnter();           // remembers the brightness
void lampExit();            // puts it back
bool lampTick();
void lampTap();             // next color
void lampBrighter();
void lampDimmer();

}  // namespace app::tools_play
