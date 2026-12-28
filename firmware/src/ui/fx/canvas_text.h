#pragma once
// Text and boxes drawn straight into an RGB565 picture, without LVGL: the Degraded pages (ui::init failed, the runtime
// sends pictures to the panel as they are). The glyphs are ui/fx/glyphs.h's, resolved per face as the native text
// resolves them. Pure C++ (host-tested).
#include <cstdint>

#include "glyphs.h"

namespace ui::fx {

struct Canvas {
  uint16_t *px;
  int w, h;    // drawing is clipped to this
  int stride;  // pixels from one row to the next
};

void canvasFill(const Canvas &c, int x, int y, int w, int h, uint16_t color);

// Every lit font pixel is a d x d dot at pitch p (d == p: solid); y is the top of the glyph cell (accent dots go two
// rows above it and one below). With glow, a (d + 2) square in halo is drawn under each dot first. Returns the end x.
int canvasText(const Canvas &c, Face f, const char *s, int x, int y, int p, int d, uint16_t ink, bool glow = false,
               uint16_t halo = 0);

}  // namespace ui::fx
