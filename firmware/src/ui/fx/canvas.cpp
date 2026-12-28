#include "canvas.h"

#include <algorithm>

namespace ui::fx {

Canvas canvasClip(const Canvas &c, int x0, int y0, int x1, int y1)
{
  Canvas r = c;
  r.x0 = std::max(c.x0, x0);
  r.y0 = std::max(c.y0, y0);
  r.w = std::min(c.w, x1);
  r.h = std::min(c.h, y1);
  return r;
}

void canvasFill(const Canvas &c, int x, int y, int w, int h, uint16_t color)
{
  int x0 = x < c.x0 ? c.x0 : x, y0 = y < c.y0 ? c.y0 : y;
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

void canvasFrame(const Canvas &c, int x, int y, int w, int h, uint16_t color)
{
  canvasFill(c, x, y, w, 1, color);
  canvasFill(c, x, y + h - 1, w, 1, color);
  canvasFill(c, x, y, 1, h, color);
  canvasFill(c, x + w - 1, y, 1, h, color);
}

int textWidth(Face f, const char *s, int p)
{
  const GlyphSet &gs = glyphSet(f);
  int n = glyphCount(s);
  return n ? (n * gs.adv - (gs.adv - gs.w)) * p : 0;
}

int canvasText(const Canvas &c, const Effects &e, Face f, const char *s, int x, int y, int p, int d, const Ink &ink)
{
  if (!e.dots) d = p;
  if (ink.ghost && e.ghosts) {
    const GlyphSet &gs = glyphSet(f);
    int n = glyphCount(s);
    for (int g = 0; g < n; g++)
      for (int row = 0; row < gs.h; row++)
        for (int col = 0; col < gs.w; col++) canvasFill(c, x + g * gs.adv * p + col * p, y + row * p, d, d, ink.ghost);
  }
  return canvasText(c, f, s, x, y, p, d, ink.c, ink.h && e.glow, ink.h);
}

namespace {

struct Box {
  int x, y, w, h;
};

// Segments a..g of one digit.
void segBoxes(int x, int y, int w, int h, int t, Box out[7])
{
  int hh = (h + 1) / 2, v = hh - t - (t + 1) / 2 - 2;
  out[0] = { x + t + 1, y, w - 2 * t - 2, t };
  out[1] = { x + w - t, y + t + 1, t, v };
  out[2] = { x + w - t, y + hh + (t + 1) / 2 + 1, t, v };
  out[3] = { x + t + 1, y + h - t, w - 2 * t - 2, t };
  out[4] = { x, y + hh + (t + 1) / 2 + 1, t, v };
  out[5] = { x, y + t + 1, t, v };
  out[6] = { x + t + 1, y + hh - t / 2, w - 2 * t - 2, t };
}

// A segment with chamfered (hexagonal) ends; grow > 0 draws the glow around it.
void segShape(const Canvas &c, const Box &b, int grow, uint16_t color)
{
  bool horiz = b.w >= b.h;
  int t = horiz ? b.h : b.w;
  for (int k = -grow; k < t + grow; k++) {
    int kk = std::clamp(k, 0, t - 1);
    int inset = std::min(kk, t - 1 - kk) / 2 - grow;
    if (horiz) canvasFill(c, b.x + inset, b.y + k, b.w - 2 * inset, 1, color);
    else canvasFill(c, b.x + k, b.y + inset, 1, b.h - 2 * inset, color);
  }
}

uint8_t segMask(char ch)
{
  // bit 0 = a ... bit 6 = g
  static const uint8_t DIGITS[] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
  if (ch >= '0' && ch <= '9') return DIGITS[ch - '0'];
  return ch == '-' ? 0x40 : 0;
}

}  // namespace

int canvasSeg(const Canvas &c, const Effects &e, const char *s, int x, int y, int w, int h, int t, int gap,
              const Ink &ink)
{
  bool glow = ink.h && e.glow, ghosts = ink.ghost && e.ghosts;
  int cx = x;
  for (; *s; s++) {
    if (*s == ':') {
      int y1 = y + (h * 3 + 5) / 10, y2 = y + (h * 65 + 50) / 100;
      if (glow) {
        canvasFill(c, cx - 2, y1 - 2, t + 4, t + 4, ink.h);
        canvasFill(c, cx - 2, y2 - 2, t + 4, t + 4, ink.h);
      }
      canvasFill(c, cx, y1, t, t, ink.c);
      canvasFill(c, cx, y2, t, t, ink.c);
      cx += t + gap;
      continue;
    }
    Box b[7];
    segBoxes(cx, y, w, h, t, b);
    uint8_t lit = segMask(*s);
    if (ghosts)
      for (int i = 0; i < 7; i++)
        if (!(lit & (1 << i))) segShape(c, b[i], 0, ink.ghost);
    if (glow)
      for (int i = 0; i < 7; i++)
        if (lit & (1 << i)) segShape(c, b[i], 2, ink.h);
    for (int i = 0; i < 7; i++)
      if (lit & (1 << i)) segShape(c, b[i], 0, ink.c);
    cx += w + gap;
  }
  return cx;
}

}  // namespace ui::fx
