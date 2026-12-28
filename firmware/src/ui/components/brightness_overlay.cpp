#include "brightness_overlay.h"

#include <cstdio>

#include "lvgl.h"
#include "../fx/dot_label.h"
#include "../runtime/runtime.h"
#include "../theme/styles.h"

namespace ui::components {

namespace {

constexpr int SEG_W = 60, SEG_H = 26, GAP = 8, VALUE_GAP = 28, TOP = 84, MAX_LEVELS = 8;
constexpr int LABEL_P = 2, VALUE_P = 4;

lv_obj_t *root_ = nullptr;
lv_obj_t *segs_[MAX_LEVELS] = {};
lv_obj_t *value_ = nullptr;
int n_ = 0, lit_ = -1;

void build(int n, const char *text)
{
  using namespace theme;
  const ThemeDef &t = current();
  n_ = n < MAX_LEVELS ? n : MAX_LEVELS;
  root_ = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(root_);
  lv_obj_set_clickable(root_, false);
  lv_obj_set_scrollable(root_, false);
  lv_obj_set_size(root_, W, H);
  lv_obj_add_style(root_, &styles().scrim, 0);

  fx::DotLook value_look = textLook(t, Ink::Ink, VALUE_P);
  const int meter_w = n_ * SEG_W + (n_ - 1) * GAP;
  const int value_w = fx::dotTextWidth(value_look, "%100");  // a fixed slot: the meter never shifts between levels
  const int left = (W - (meter_w + VALUE_GAP + value_w)) / 2;
  for (int k = 0; k < n_; k++) {
    segs_[k] = lv_obj_create(root_);
    lv_obj_remove_style_all(segs_[k]);
    lv_obj_set_clickable(segs_[k], false);
    lv_obj_set_scrollable(segs_[k], false);
    lv_obj_set_pos(segs_[k], left + k * (SEG_W + GAP), TOP);
    lv_obj_set_size(segs_[k], SEG_W, SEG_H);
    lv_obj_add_style(segs_[k], &styles().meter_off, 0);
    lv_obj_add_style(segs_[k], &styles().meter_on, LV_STATE_CHECKED);  // lit
  }
  // Text lines start 2 p above their cells' first row: the label's cells end 8 px above the meter, the level's cells
  // sit on the meter's bottom edge.
  const fx::Face face = (fx::Face)t.text;
  const int label_cells = fx::glyphSet(face).h * LABEL_P, value_cells = fx::glyphSet(face).h * VALUE_P;
  lv_obj_t *label = fx::dotLabel(root_, textLook(t, Ink::Dim, LABEL_P), text);
  lv_obj_set_pos(label, left, TOP - 8 - label_cells - 2 * LABEL_P);
  value_ = fx::dotLabel(root_, value_look);
  lv_obj_set_pos(value_, left + meter_w + VALUE_GAP, TOP + SEG_H - value_cells - 2 * VALUE_P);
}

}  // namespace

void brightnessShow(int pct, const int *levels, int n, const char *label)
{
  if (!nativeLayer()) return;  // Degraded: no LVGL
  if (root_ && n != n_) brightnessHide();
  if (!root_) build(n, label);
  int lit = 0;
  for (int k = 0; k < n_; k++) lit += pct >= levels[k];
  lit = lit < 1 ? 1 : lit;
  if (lit != lit_) {
    for (int k = 0; k < n_; k++) lv_obj_set_state(segs_[k], LV_STATE_CHECKED, k < lit);
    lit_ = lit;
  }
  char v[8];
  snprintf(v, sizeof(v), "%%%d", pct);
  fx::dotLabelText(value_, v);
}

void brightnessHide()
{
  if (!root_) return;
  lv_obj_delete(root_);  // the segments and labels with it
  root_ = nullptr;
  value_ = nullptr;
  for (lv_obj_t *&s : segs_) s = nullptr;
  n_ = 0;
  lit_ = -1;
}

bool brightnessShown() { return root_ != nullptr; }

}  // namespace ui::components
