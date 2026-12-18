#pragma once
// A small one-color pixel sprite (a bell, an arrow, a bolt) from rows of '#' and '.', each '#' a scale x scale block:
// a plain lv_obj that fills its blocks in LV_EVENT_DRAW_MAIN. The rows must outlive the object (static tables).
#include "lvgl.h"

namespace ui::fx {

lv_obj_t *sprite(lv_obj_t *parent, const char *const *rows, int n, int scale, lv_color_t color);
void spriteColor(lv_obj_t *obj, lv_color_t color);
// Other rows of the same size (a different pictogram).
void spriteRows(lv_obj_t *obj, const char *const *rows, int n);

}  // namespace ui::fx
