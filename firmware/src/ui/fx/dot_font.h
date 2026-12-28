#pragma once
// The theme text faces as LVGL fonts (architecture/gui-lvgl/02-target-architecture.md 6.1): a dot-matrix glyph set
// (ui/fx/glyphs.h) drawn at a pitch p with dots of size d, optionally grown for a glow (ui/fx/dot_raster.h). Plain
// lv_font_t: lv_label lays out, aligns, clips and scrolls them like any font.
#include "lvgl.h"
#include "glyphs.h"

namespace ui::fx {

// d = 0: solid pixels (d = p). The font is made on first use and kept for the life of LVGL (one per distinct
// face/p/d/grow; a bounded set, see dot_font.cpp). LVGL's task only. nullptr when out of memory.
const lv_font_t *dotFont(Face face, int p, int d = 0, int grow = 0);

// The line height of dotFont(face, p, ...): (h + 4) * p. The cell's row 0 sits 2 * p below the line's top.
int dotLineHeight(Face face, int p);
// Width of n glyphs (the pen advance, trailing gap included).
int dotAdvance(Face face, int p, int n);

}  // namespace ui::fx
