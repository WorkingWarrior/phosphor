#include "dot_raster.h"

#include <cstring>

namespace ui::fx {

DotMetrics dotMetrics(const GlyphSet &gs, DotSpec s)
{
  DotMetrics m;
  m.box_w = (gs.w - 1) * s.p + s.d + 2 * s.grow;
  m.box_h = (gs.h + 3) * s.p + s.d + 2 * s.grow;  // rows -2 .. h + 1 (accents above and below)
  m.adv = gs.adv * s.p;
  m.line_h = (gs.h + 4) * s.p;
  m.ofs_x = -s.grow;
  m.ofs_y = -s.grow;
  return m;
}

void rasterize(const GlyphSet &gs, const Glyph &g, DotSpec s, uint8_t *out, int stride)
{
  DotMetrics m = dotMetrics(gs, s);
  for (int y = 0; y < m.box_h; y++) memset(out + y * stride, 0, m.box_w);
  const int size = s.d + 2 * s.grow;
  auto dot = [&](int col, int row) {  // row counts from the accent row two above the cell
    int x0 = col * s.p, y0 = row * s.p;
    for (int y = y0; y < y0 + size && y < m.box_h; y++) {
      for (int x = x0; x < x0 + size && x < m.box_w; x++) out[y * stride + x] = 255;
    }
  };
  for (int row = 0; row < gs.h; row++) {
    for (int col = 0; col < gs.w; col++) {
      if (g.rows[row] & (1 << (gs.w - 1 - col))) dot(col, row + 2);
    }
  }
  for (int col = 0; col < 5; col++) {
    int c = col + gs.accent_dx;
    if (c >= gs.w) break;
    if (g.top & (0x10 >> col)) dot(c, 0);
    if (g.bot & (0x10 >> col)) dot(c, gs.h + 3);
  }
}

}  // namespace ui::fx
