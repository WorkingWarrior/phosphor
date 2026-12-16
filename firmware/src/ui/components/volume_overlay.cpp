#include "volume_overlay.h"

#include "lvgl.h"
#include "../fx/dot_label.h"
#include "../runtime/runtime.h"
#include "../theme/styles.h"

namespace ui::components {

namespace {
constexpr int BARS = 20;
lv_obj_t *root_ = nullptr;
lv_obj_t *bars_[BARS] = {};
int lit_ = -1;
}  // namespace

void volumeShow(int volume, const char *label)
{
  if (!nativeLayer()) return;
  const theme::ThemeDef &t = theme::current();
  if (!root_) {
    root_ = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(root_);
    lv_obj_set_clickable(root_, false);
    lv_obj_set_scrollable(root_, false);
    lv_obj_set_pos(root_, 140, 62);
    lv_obj_set_size(root_, 360, 46);
    lv_obj_add_style(root_, &theme::styles().surface, 0);
    lv_obj_set_style_border_color(root_, lv_color_hex(t.pal.ink_dim), 0);
    lv_obj_set_style_border_width(root_, 1, 0);
    fx::DotLook look = theme::textLook(t, theme::Ink::Ink, 2);
    lv_obj_t *l = fx::dotLabel(root_, look, label);
    lv_obj_set_pos(l, 18, 16 - 2 * look.p);
    int x = 18 + fx::dotTextWidth(look, label) + 10;
    for (int i = 0; i < BARS; i++) {
      bars_[i] = lv_obj_create(root_);
      lv_obj_remove_style_all(bars_[i]);
      lv_obj_set_clickable(bars_[i], false);
      lv_obj_set_pos(bars_[i], x + i * 12, 16);
      lv_obj_set_size(bars_[i], 8, 14);
      // Unlit: a ghost outline (a filled ghost bar is too close to the ink on the C64); lit: filled with the ink.
      lv_obj_set_style_border_color(bars_[i], lv_color_hex(t.pal.ghost), 0);
      lv_obj_set_style_border_width(bars_[i], 1, 0);
      lv_obj_set_style_border_width(bars_[i], 0, LV_STATE_CHECKED);
      lv_obj_set_style_bg_color(bars_[i], lv_color_hex(t.pal.ink), LV_STATE_CHECKED);
      lv_obj_set_style_bg_opa(bars_[i], LV_OPA_COVER, LV_STATE_CHECKED);
      if (t.glow) {
        lv_obj_set_style_outline_color(bars_[i], lv_color_hex(t.pal.halo), LV_STATE_CHECKED);
        lv_obj_set_style_outline_width(bars_[i], 1, LV_STATE_CHECKED);
      }
    }
    lit_ = -1;
  }
  int lit = volume / 5;
  if (lit != lit_) {
    for (int i = 0; i < BARS; i++) lv_obj_set_state(bars_[i], LV_STATE_CHECKED, i < lit);
    lit_ = lit;
  }
}

void volumeHide()
{
  if (!root_) return;
  lv_obj_delete(root_);
  root_ = nullptr;
  for (lv_obj_t *&b : bars_) b = nullptr;
  lit_ = -1;
}

}  // namespace ui::components
