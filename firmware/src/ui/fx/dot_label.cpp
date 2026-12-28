#include "dot_label.h"

#include <cstring>
#include <string>

#include "dot_font.h"

namespace ui::fx {

namespace {

// Children, back to front: [shadow] [ghost] [glow] main. The main label is always the last child.
enum : uint32_t { HAS_SHADOW = 1, HAS_GHOST = 2, HAS_GLOW = 4 };

lv_obj_t *layer(lv_obj_t *parent, const lv_font_t *font, lv_color_t c, int dx, int dy)
{
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, c, 0);
  lv_obj_set_pos(l, dx, dy);
  return l;
}

uint32_t flags(lv_obj_t *dl) { return (uint32_t)(uintptr_t)lv_obj_get_user_data(dl); }

std::string ghostText(const char *text)
{
  static const char FULL[] = "\xE2\x96\x88";  // U+2588, GHOST_CP
  std::string g;
  for (int i = glyphCount(text); i > 0; i--) g += FULL;
  return g;
}

}  // namespace

lv_obj_t *dotLabel(lv_obj_t *parent, const DotLook &look, const char *text)
{
  lv_obj_t *dl = lv_obj_create(parent);
  lv_obj_remove_style_all(dl);
  lv_obj_set_clickable(dl, false);
  lv_obj_set_scrollable(dl, false);
  lv_obj_set_size(dl, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  int d = look.d && look.d < look.p ? look.d : look.p;
  const lv_font_t *font = dotFont(look.face, look.p, d);
  uint32_t f = 0;
  if (look.shadow) {
    layer(dl, font, look.shadow_c, 2, 2);
    f |= HAS_SHADOW;
  }
  if (look.ghost) {
    layer(dl, font, look.ghost_c, 0, 0);
    f |= HAS_GHOST;
  }
  if (look.glow) {
    layer(dl, dotFont(look.face, look.p, d, 1), look.glow_c, 0, 0);
    f |= HAS_GLOW;
  }
  layer(dl, font, look.ink, 0, 0);
  lv_obj_set_user_data(dl, (void *)(uintptr_t)f);
  dotLabelText(dl, text);
  return dl;
}

lv_obj_t *dotLabelMain(lv_obj_t *dl) { return lv_obj_get_child(dl, -1); }

void dotLabelText(lv_obj_t *dl, const char *text)
{
  lv_obj_t *main = dotLabelMain(dl);
  const char *now = lv_label_get_text(main);
  if (now && strcmp(now, text) == 0) return;  // unchanged: nothing to invalidate
  uint32_t f = flags(dl);
  int i = 0;
  if (f & HAS_SHADOW) lv_label_set_text(lv_obj_get_child(dl, i++), text);
  if (f & HAS_GHOST) lv_label_set_text(lv_obj_get_child(dl, i++), ghostText(text).c_str());
  if (f & HAS_GLOW) lv_label_set_text(lv_obj_get_child(dl, i++), text);
  lv_label_set_text(main, text);
}

// Setting a style property invalidates even when the value is the same: only changes are set.
void dotLabelInk(lv_obj_t *dl, lv_color_t ink, bool glow, lv_color_t glow_c)
{
  lv_obj_t *main = dotLabelMain(dl);
  if (!lv_color_eq(lv_obj_get_style_text_color(main, LV_PART_MAIN), ink)) lv_obj_set_style_text_color(main, ink, 0);
  if (flags(dl) & HAS_GLOW) {
    lv_obj_t *g = lv_obj_get_child(dl, -2);
    lv_opa_t opa = glow ? LV_OPA_COVER : LV_OPA_TRANSP;
    if (!lv_color_eq(lv_obj_get_style_text_color(g, LV_PART_MAIN), glow_c)) lv_obj_set_style_text_color(g, glow_c, 0);
    if (lv_obj_get_style_text_opa(g, LV_PART_MAIN) != opa) lv_obj_set_style_text_opa(g, opa, 0);
  }
}

void dotLabelShadow(lv_obj_t *dl, bool on)
{
  if (!(flags(dl) & HAS_SHADOW)) return;
  lv_obj_t *sh = lv_obj_get_child(dl, 0);
  if (lv_obj_is_hidden(sh) == on) lv_obj_set_hidden(sh, !on);
}

void dotLabelScroll(lv_obj_t *dl, int width)
{
  for (uint32_t i = 0; i < lv_obj_get_child_count(dl); i++) {
    lv_obj_t *l = lv_obj_get_child(dl, (int32_t)i);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_width(l, width);
  }
}

void dotLabelSpace(lv_obj_t *dl, int px)
{
  if (lv_obj_get_style_text_letter_space(dotLabelMain(dl), LV_PART_MAIN) == px) return;
  for (uint32_t i = 0; i < lv_obj_get_child_count(dl); i++) lv_obj_set_style_text_letter_space(lv_obj_get_child(dl, i), px, 0);
}

int dotTextWidth(const DotLook &look, const char *text) { return dotAdvance(look.face, look.p, glyphCount(text)); }

}  // namespace ui::fx
