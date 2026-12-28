#pragma once

// The moving parts of the radio page: the companion slot left of the equalizer (a dancing couple that follows the
// beat, a cassette with turning reels, or nothing) and the equalizer itself in five looks (bars, peaks, mirror, VU
// needles, oscilloscope). Hold the slot or the equalizer to change it; the choice is kept. This makes their frames; the
// native page draws them (ui/screens/radio_screen, ui/fx/visualizer).

#include <stdint.h>
#include <string>

#include "../../../app/radio/Radio.h"

constexpr int RADIO_EQ_X = 426;       // the equalizer starts here
constexpr int RADIO_SLOT_X = 343;     // the companion slot, 78 x 96 px
constexpr int RADIO_SLOT_Y = 28;

bool RadioFace_Slot();             // false = no companion: the page uses the room (longer name, wider dial)
// The companion's next frame: 26 x 32 RGB565 cells (0 unlit), the unlit dot's color and the colors that glow with their
// glows. False: no companion.
bool RadioFace_Companion(uint16_t *cells, uint16_t &unlit, uint16_t glow_key[2], uint16_t glow[2]);
// The equalizer's next frame (levels and peaks 0..10, VU needles 0..1, the scope's wave); returns the look (0 bars,
// 1 peaks, 2 mirror, 3 VU, 4 scope).
int RadioFace_Spectrum(uint8_t level[RADIO_BANDS], uint8_t peak[RADIO_BANDS], float vu[2], int8_t trace[RADIO_TRACE]);
bool RadioFace_Hold(int x, int y);  // long press on the radio page; true = it was on the slot or the equalizer
void RadioFace_Command(const std::string &arg);  // HTTP /cmd name=radioface: eq, comp, eq<n>, comp<n>
std::string RadioFace_Status();         // for /status: companion, equalizer, tempo
