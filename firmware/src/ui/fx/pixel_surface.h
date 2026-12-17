#pragma once
// A surface the owner rasterises itself (02-target-architecture.md 6.2): an LVGL object whose pixels come from a
// callback, for the ambient scenes. Opaque. When the area being redrawn lies in an RGB565 draw buffer with nothing
// queued under it (the opaque full-screen case: the surface is the top object that covers the area, so LVGL draws
// nothing below it), the callback writes straight into that buffer; otherwise into the surface's own buffer (allocated
// on first need, freed with the object), which is then drawn as an image. Overlays, banners and transitions compose
// over it like over any object.
#include <cstdint>

#include "lvgl.h"

namespace ui::fx {

// Writes the surface's pixels x0..x1, y0..y1 (inclusive, in surface coordinates) as RGB565: the pixel (x0, y0) at
// dst[0], a row stride pixels apart. Called from the draw callback, in the UI task.
using Raster = void (*)(void *ctx, uint16_t *dst, int stride, int x0, int y0, int x1, int y1);

lv_obj_t *pixelSurface(lv_obj_t *parent, int x, int y, int w, int h, Raster raster, void *ctx);
// The pixels changed: the whole surface is redrawn at the next refresh.
void pixelSurfaceChanged(lv_obj_t *obj);

}  // namespace ui::fx
