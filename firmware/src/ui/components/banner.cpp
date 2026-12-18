#include "banner.h"

#include <cstring>
#include <string>

#include "lvgl.h"
#include "../fx/dot_label.h"
#include "../runtime/runtime.h"
#include "../theme/styles.h"

namespace ui::components {

namespace {
lv_obj_t *root_ = nullptr;
std::string text_;
}  // namespace

void bannerShow(const char *text)
{
  if (!nativeLayer()) return;
  if (root_ && text_ == text) return;
  bannerHide();
  text_ = text;
  const theme::ThemeDef &t = theme::current();
  const bool c64 = t.text == theme::TextFace::C64;
  fx::DotLook look = theme::textLook(t, c64 ? theme::Ink::Dim : theme::Ink::Ink, 2);
  int w = fx::dotTextWidth(look, text);
  if (t.text != theme::TextFace::Vfd && w > W - 80) {  // a long line in the machine fonts: half-size glyphs
    look = theme::textLook(t, c64 ? theme::Ink::Dim : theme::Ink::Ink, 1);
    w = fx::dotTextWidth(look, text);
  }
  int bw = w + 40 < W - 40 ? w + 40 : W - 40, bh = 32;
  root_ = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(root_);
  lv_obj_set_clickable(root_, false);
  lv_obj_set_scrollable(root_, false);
  lv_obj_set_pos(root_, (W - bw) / 2, 128);
  lv_obj_set_size(root_, bw, bh);
  if (t.text_shadow) {  // the Amiga's raised panel over the picture
    lv_obj_set_style_bg_color(root_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_50, 0);
    lv_obj_set_style_border_color(root_, lv_color_hex(t.panel_hi), 0);
    lv_obj_set_style_border_width(root_, 2, 0);
  } else {
    lv_obj_set_style_bg_color(root_, t.glow ? lv_color_hex(t.pal.surface) : lv_color_black(), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(root_, lv_color_hex(c64 ? t.pal.ink : t.pal.ink_dim), 0);
    lv_obj_set_style_border_width(root_, 1, 0);
  }
  lv_obj_t *l = fx::dotLabel(root_, look, text);
  lv_obj_set_pos(l, (bw - w) / 2, (look.p == 1 ? 12 : 9) - 2 * look.p);
}

void bannerHide()
{
  if (!root_) return;
  lv_obj_delete(root_);
  root_ = nullptr;
  text_.clear();
}

}  // namespace ui::components
