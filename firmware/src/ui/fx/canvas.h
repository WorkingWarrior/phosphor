#pragma once
// Boxes, text and seven-segment digits drawn straight into an RGB565 picture, without LVGL: the Degraded pages
// (ui::init failed, the runtime sends pictures to the panel as they are), and the scenes and pictures that draw into a
// pixel surface (a native screen's raster, or a picture a screen shows). The glyphs are ui/fx/glyphs.h's, resolved per
// face as the native text resolves them. Pure C++ (host-tested).
#include <cstdint>

#include "glyphs.h"

namespace ui::fx {

struct Canvas {
  uint16_t *px;
  int w, h;            // drawing is clipped to x < w, y < h
  int stride;          // pixels from one row to the next
  int x0 = 0, y0 = 0;  // and to x >= x0, y >= y0
};

// c clipped further to [x0, x1) x [y0, y1) (the same coordinates: nothing moves).
Canvas canvasClip(const Canvas &c, int x0, int y0, int x1, int y1);

void canvasFill(const Canvas &c, int x, int y, int w, int h, uint16_t color);
inline void canvasClear(const Canvas &c, uint16_t color) { canvasFill(c, c.x0, c.y0, c.w - c.x0, c.h - c.y0, color); }
void canvasFrame(const Canvas &c, int x, int y, int w, int h, uint16_t color);  // 1 px outline

// Every lit font pixel is a d x d dot at pitch p (d == p: solid); y is the top of the glyph cell (accent dots go two
// rows above it and one below). With glow, a (d + 2) square in halo is drawn under each dot first. Returns the end x.
int canvasText(const Canvas &c, Face f, const char *s, int x, int y, int p, int d, uint16_t ink, bool glow = false,
               uint16_t halo = 0);

// A text or digit color with its glow and its unlit cells; 0 = none (black is never a glow or a ghost).
struct Ink {
  uint16_t c;
  uint16_t h = 0;
  uint16_t ghost = 0;
};
// The VFD effects a theme has (ui/theme ThemeDef ghosts, glow, dots).
struct Effects {
  bool ghosts = false;  // draw Ink.ghost: every cell of every glyph, under the text
  bool glow = false;    // draw Ink.h
  bool dots = false;    // dots of size d; false: solid (d = p)
};
int canvasText(const Canvas &c, const Effects &e, Face f, const char *s, int x, int y, int p, int d, const Ink &ink);
inline int canvasText(const Canvas &c, const Effects &e, Face f, const char *s, int x, int y, int p, const Ink &ink)
{
  return canvasText(c, e, f, s, x, y, p, p, ink);
}
int textWidth(Face f, const char *s, int p);

// Seven-segment digits with chamfered ends (the VFD's): s holds digits, ' ', '-' and ':'; a digit is w x h with segments
// t thick, gap apart. Returns the end x.
int canvasSeg(const Canvas &c, const Effects &e, const char *s, int x, int y, int w, int h, int t, int gap,
              const Ink &ink);

}  // namespace ui::fx
