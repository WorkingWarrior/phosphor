#pragma once
// Dot-matrix text with the VFD effects, from plain lv_labels (no custom drawing): the text in a dot font
// (ui/fx/dot_font.h), and behind it, when the look asks, a glow (the same text in the font grown by a pixel), the unlit
// cells (one full-cell glyph per character in the ghost color) and a drop shadow. One plain container holds them; set
// its position and alignment like any object, and the text only through dotLabelText so the layers stay in step.
#include "lvgl.h"
#include "glyphs.h"

namespace ui::fx {

struct DotLook {
  Face face;
  uint8_t p, d;           // pitch and dot size (d == p or 0: solid)
  lv_color_t ink;
  bool glow, ghost, shadow;
  lv_color_t glow_c, ghost_c, shadow_c;
};

lv_obj_t *dotLabel(lv_obj_t *parent, const DotLook &look, const char *text = "");
void dotLabelText(lv_obj_t *dl, const char *text);
// Ink and glow colors only (an alarm switched on or off); the layers stay.
void dotLabelInk(lv_obj_t *dl, lv_color_t ink, bool glow, lv_color_t glow_c);
// Shows or hides the drop shadow (a label made with one; the Amiga's chosen preset reads black on orange without it).
void dotLabelShadow(lv_obj_t *dl, bool on);
// Extra space between letters, px (negative: tighter), on every layer.
void dotLabelSpace(lv_obj_t *dl, int px);
// Fixes the label's width; a longer text rolls round inside it (LVGL's circular scroll, every layer in step).
void dotLabelScroll(lv_obj_t *dl, int width);
// The text label itself (for lv_label_set_long_mode and a fixed width).
lv_obj_t *dotLabelMain(lv_obj_t *dl);
// Width of a text in this look (the advance of every glyph).
int dotTextWidth(const DotLook &look, const char *text);

}  // namespace ui::fx
