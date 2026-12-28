#pragma once
// The 640x172 RGB565 picture the legacy scenes and pictures draw into (ui/fx/canvas does the drawing): the board's
// canvas, or for one frame a native screen's raster (the scenes', the runner's world). Global until each scene takes
// its surface as a parameter (02 section 6.2: state owned by the scene object).
#include <stdint.h>
#include "../fx/canvas.h"

namespace surface {
constexpr int W = 640, H = 172;
void set(uint16_t *px);  // keeps the clip box (as the legacy kit did)
uint16_t *pixels();
const ui::fx::Canvas &canvas();
void clip(int x0, int y0, int x1, int y1);  // drawing stays inside [x0, x1) x [y0, y1) until noClip
void noClip();
void clear(uint16_t color);  // the whole picture, whatever the clip box
}  // namespace surface
