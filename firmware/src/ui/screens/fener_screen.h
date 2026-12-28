#pragma once

// Fener Bekcisi, the lighthouse keeper (batch 3d): the colour print behind the glass, with the unlit segments' faint
// ghosts, as one picture, and every LCD segment as an alpha mask image shown in ink while lit, with its drop shadow. The art comes from the
// caller (generated tables in flash); the screen decodes it once into buffers it owns.

#include <cstdint>

#include "lvgl.h"
#include "../../model/views.h"

namespace ui::screens {

struct LcdSeg {
  int16_t x, y;
  uint16_t w, h;
  uint32_t off;  // into bits: w x h bits, row-major, MSB first, each row padded to a whole byte
};

struct FenerArt {
  const uint16_t *backdrop_rle = nullptr;  // (run, RGB565) pairs covering 640 x 172 row by row
  uint32_t backdrop_len = 0;               // uint16 values
  const LcdSeg *segs = nullptr;
  const uint8_t *bits = nullptr;
  const bool *ghosted = nullptr;  // per segment: an unlit one shows faintly
  int count = 0;
  uint16_t ink = 0;               // RGB565
  uint8_t ghost_pct = 0, shadow_pct = 0;
  int8_t shadow_dx = 0, shadow_dy = 0;
};

// The device's art: the tables tools/fener_lcd.py generates into fener_art.*.
FenerArt fenerLcdArt();

struct FenerScreen;
FenerScreen *fenerCreate(lv_obj_t *parent, const FenerArt &art);
void fenerUpdate(FenerScreen *s, const model::FenerView &v);
void fenerDelete(FenerScreen *s);

}  // namespace ui::screens
