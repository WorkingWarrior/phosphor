#pragma once

// QMI8658 motion sensor (accelerometer only) on the main I2C bus: where "down" is on the screen, shakes and knocks on
// the desk. Sampled by its own task, as fast as the page on screen needs (see Motion.cpp).

#include <Arduino.h>
#include "../../../hw/i2c_bsp.h"

bool Motion_Begin(I2cMasterBus *bus);
bool Motion_Ok();
// V2: read tilt pages only while the board moves (any-motion on INT1, through the TCA9554 to GPIO8). The board calls
// Motion_ExpanderEdge from its GPIO8 interrupt.
bool Motion_UseWakeInterrupt();
void Motion_ExpanderEdge();
// Accelerometer off (and with it the any-motion interrupt) for a night sleep, and back on.
void Motion_Sleep(bool asleep);
void Motion_Update();
// Smoothed gravity (where things fall) in screen axes (x right, y down, z out of the glass), in g.
void Motion_Gravity(float &x, float &y, float &z);
// Raw acceleration in sensor axes, in g (for /cmd state while mapping the axes).
void Motion_Raw(float &x, float &y, float &z);
// Shaking right now, 0 (still) .. 1 (hard), decays within a second after it stops.
float Motion_Shake();
// True once per knock (a short sharp tap on the desk or the case).
bool Motion_TakeKnock();
// Diagnostics for /status: knocks counted since boot, and the biggest jump off the baseline (g) in the last ~4 s.
uint32_t Motion_KnockCount();
float Motion_KnockPeak();
// Accelerometer reads in the last full second (500 on knock pages, 50 on tilt pages, 0 when nobody asks; on V2 tilt
// pages read only while the board moves).
uint32_t Motion_ReadRate();
