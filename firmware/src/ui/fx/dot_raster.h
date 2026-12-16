#pragma once
// A glyph of ui/fx/glyphs.h as an A8 bitmap (pure C++, host-tested): every font pixel is a p x p cell with a d x d dot
// at its top left (d == p: solid pixels, d < p: the VFD's separate dots), grown by `grow` px on every side (the VFD
// glow drawn under the dots). The box spans the glyph's accent rows too: two rows above the cell, one below.
#include <cstdint>

#include "glyphs.h"

namespace ui::fx {

struct DotSpec {
  uint8_t p, d, grow;
};

struct DotMetrics {
  int box_w, box_h;  // the bitmap
  int adv;           // pen advance per glyph
  int line_h;        // one text line; the cell's row 0 is 2 * p below the line's top
  int ofs_x, ofs_y;  // the box against the pen (ofs_x) and against the line's top (ofs_y, down)
};
DotMetrics dotMetrics(const GlyphSet &gs, DotSpec s);

// Writes box_w x box_h bytes (0 or 255), rows `stride` bytes apart.
void rasterize(const GlyphSet &gs, const Glyph &g, DotSpec s, uint8_t *out, int stride);

}  // namespace ui::fx
