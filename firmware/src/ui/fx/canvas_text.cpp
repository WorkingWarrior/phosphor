#include "canvas_text.h"

namespace ui::fx {

void canvasFill(const Canvas &c, int x, int y, int w, int h, uint16_t color)
{
  int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
  int x1 = x + w > c.w ? c.w : x + w, y1 = y + h > c.h ? c.h : y + h;
  for (int yy = y0; yy < y1; yy++) {
    uint16_t *row = c.px + yy * c.stride;
    for (int xx = x0; xx < x1; xx++) row[xx] = color;
  }
}

// Calls dot(x, y) for every lit cell of the string (glyph rows, then the accent dots), as the legacy kit did.
template <typename F>
static int forEachDot(Face f, const char *s, int x, int y, int p, F dot)
{
  const GlyphSet &gs = glyphSet(f);
  int cx = x;
  while (*s) {
    uint32_t cp = nextCodepoint(s);
    if (cp != ' ') {
      Glyph g = resolve(f, cp);
      for (int row = 0; row < gs.h; row++)
        for (int col = 0; col < gs.w; col++)
          if (g.rows[row] & (1 << (gs.w - 1 - col))) dot(cx + col * p, y + row * p);
      for (int col = 0; col < 5; col++) {
        int ax = cx + (col + gs.accent_dx) * p;
        if (g.top & (0x10 >> col)) dot(ax, y - 2 * p);
        if (g.bot & (0x10 >> col)) dot(ax, y + (gs.h + 1) * p);
      }
    }
    cx += gs.adv * p;
  }
  return cx;
}

int canvasText(const Canvas &c, Face f, const char *s, int x, int y, int p, int d, uint16_t ink, bool glow,
               uint16_t halo)
{
  if (glow) forEachDot(f, s, x, y, p, [&](int px, int py) { canvasFill(c, px - 1, py - 1, d + 2, d + 2, halo); });
  return forEachDot(f, s, x, y, p, [&](int px, int py) { canvasFill(c, px, py, d, d, ink); });
}

}  // namespace ui::fx
