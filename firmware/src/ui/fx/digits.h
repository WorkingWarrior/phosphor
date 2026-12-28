#pragma once
// Clock digits in the theme's digit face (ui/theme/theme_def.h DigitStyle, geometry in ui/fx/digit_runs.h): a plain
// lv_obj that draws its runs with lv_draw_fill in LV_EVENT_DRAW_MAIN; its state lives in the LVGL heap and goes with
// the object (LV_EVENT_DELETE). (02 4.8 asks for an lv_obj_class_t; LVGL 9.6 keeps lv_obj_class_t's fields in its
// private headers, so the same thing is done with events on a plain object.)
#include "lvgl.h"
#include "digit_runs.h"

namespace ui::fx {

// The object is the slot it is given (x, y, w, h); the digits sit in it at its left edge, or centered.
struct DigitsLook {
  DigitGeom geom;
  const theme::ThemeDef *theme;
  bool centered;
  bool ghosts;  // Seg7: the unlit segments too, where the theme has them
};

lv_obj_t *digits(lv_obj_t *parent, const DigitsLook &look, const char *text = "");
// Text: up to 8 of '0'-'9', ':', '-', ' '. hot: the accent colors (a running timer, the alarm time while on). Invalidates
// only on a change.
void digitsSet(lv_obj_t *obj, const char *text, bool hot = false);
// Off: the lit parts in the theme's ghost / switched-off color (an alarm time while the alarm is off).
void digitsOff(lv_obj_t *obj, bool off);

}  // namespace ui::fx
