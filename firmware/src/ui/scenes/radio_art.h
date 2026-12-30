#pragma once

// The moving parts of the radio page that are made here and drawn by the native page (ui/screens/radio_screen,
// ui/fx/visualizer): the companion left of the equalizer (a dancing couple that follows the beat, or a cassette with
// turning reels) as a 26 x 32 dot matrix, and the equalizer's ballistics (falling levels and peaks, VU needles).

#include <stdint.h>
#include "../../model/views.h"

namespace scenes {

constexpr int RADIO_ART_BANDS = model::RadioView::BANDS;

struct RadioBeat {
  bool on;         // a steady beat is heard
  float bpm;
  float phase;     // 0..1 within the beat
  uint32_t count;  // beats so far
};

// The companion's next frame: slot 0 dancers, 1 cassette, other: none (false). Cells: 26 x 32 RGB565 (0 unlit); the
// unlit dot's color, and the colors that glow with their glows.
bool radioCompanion(int slot, bool playing, const RadioBeat &beat, int64_t now_ms, uint16_t *cells, uint16_t &unlit,
                    uint16_t glow_key[2], uint16_t glow[2]);
// One equalizer step from the radio's band levels (0..10): the shown levels fall one step a frame, the peaks hold, then
// fall. Call once a frame.
void radioSpectrum(const uint8_t levels[RADIO_ART_BANDS], uint8_t level[RADIO_ART_BANDS], uint8_t peak[RADIO_ART_BANDS]);
// One step of the two VU needles (0..1) towards the channels' RMS (quick up, slow down); radioNeedles: where they are.
void radioVu(const float rms[2], float vu[2]);
void radioNeedles(float vu[2]);

}  // namespace scenes
