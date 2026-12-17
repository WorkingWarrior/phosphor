#pragma once
// A matrix of dots (the VFD weather sky, 02 4.7 dot_matrix): cols x rows cells at pitch px, each a dot x dot square,
// unlit ones faint, lit ones in their color with a glow square (a pixel wider each side) behind the colors that have
// one. An lv_canvas: the dots are written into its RGB565 buffer (LVGL heap, PSRAM) when the cells change, and only
// the rectangle of cells that changed is invalidated, so LVGL composes one image area instead of a fill per dot.
#include <cstdint>

#include "lvgl.h"

namespace ui::fx {

struct DotMatrixLook {
  uint16_t cols, rows;
  uint8_t pitch, dot;
  uint16_t surface;         // between the dots (RGB565, as all colors here)
  uint16_t unlit;           // the faint unlit dot
  uint16_t glow_key[2];     // cell colors that glow
  uint16_t glow[2];         // their glow colors
};

lv_obj_t *dotMatrix(lv_obj_t *parent, const DotMatrixLook &look);
// The colors only (unlit, the glowing colors and their glows); redraws when they change.
void dotMatrixLook(lv_obj_t *obj, uint16_t unlit, const uint16_t glow_key[2], const uint16_t glow[2]);
// A picture behind the dots instead of the surface color (the Amiga's backdrop): px at the matrix's corner, stride px a
// row, nullptr for the surface again; changed: its pixels changed. Unlit dots are not drawn over it.
void dotMatrixBackdrop(lv_obj_t *obj, const uint16_t *px, int stride, bool changed);
// cells: cols * rows RGB565 values, row by row, 0 unlit.
void dotMatrixSet(lv_obj_t *obj, const uint16_t *cells);

}  // namespace ui::fx
