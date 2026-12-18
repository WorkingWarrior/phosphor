#pragma once
// Small helpers the screens share (internal to ui/screens): plain styled objects, legacy-positioned dot text, change-only
// setters, and the full-screen RGB565 picture that carries a legacy scene under a native screen until it migrates.
#include <cstring>
#include <string>

#include "lvgl.h"
#include "../fx/digits.h"
#include "../fx/dot_label.h"
#include "../runtime/runtime.h"
#include "../theme/styles.h"
#include "../theme/theme_def.h"

namespace ui::screens {

inline lv_color_t C(theme::Rgb v) { return lv_color_hex(v); }

inline lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t c, lv_opa_t opa = LV_OPA_COVER)
{
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_clickable(o, false);
  lv_obj_set_scrollable(o, false);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, c, 0);
  lv_obj_set_style_bg_opa(o, opa, 0);
  return o;
}

// Position and size only on a change. Compared with the style values, not the coordinates: those lag until the
// next layout pass, so two moves in one frame would compare against the old place.
inline void setPos(lv_obj_t *o, int x, int y)
{
  if (lv_obj_get_style_x(o, LV_PART_MAIN) != x || lv_obj_get_style_y(o, LV_PART_MAIN) != y) lv_obj_set_pos(o, x, y);
}

inline void setSize(lv_obj_t *o, int w, int h)
{
  if (lv_obj_get_style_width(o, LV_PART_MAIN) != w || lv_obj_get_style_height(o, LV_PART_MAIN) != h)
    lv_obj_set_size(o, w, h);
}

// Closes up the letters of a dot label whose text would be wider than room px (the Amiga's and C64's wide faces);
// returns the width it takes.
inline int fitText(lv_obj_t *dl, const fx::DotLook &look, const char *text, int room)
{
  int w = fx::dotTextWidth(look, text), n = 0, space = 0;
  for (const char *c = text; *c; c++) n += ((uint8_t)*c & 0xC0) != 0x80;
  if (w > room && n > 1) space = -((w - room + n - 2) / (n - 1));
  fx::dotLabelSpace(dl, space);
  return w + space * (n > 1 ? n - 1 : 0);
}

// A screen's root: the whole strip on the theme's surface (a local bg style would hide the surface style's).
inline lv_obj_t *screenRoot(lv_obj_t *parent)
{
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_clickable(o, false);
  lv_obj_set_scrollable(o, false);
  lv_obj_set_size(o, W, H);
  lv_obj_add_style(o, &theme::styles().surface, 0);
  return o;
}

// The Workbench's raised panel: it darkens what is behind it to half, lit edges top and left, shaded bottom and right
// (02: native styles, not a pixel pass).
inline lv_obj_t *bevel(lv_obj_t *parent, int x, int y, int w, int h, const theme::ThemeDef &t)
{
  lv_obj_t *p = box(parent, x, y, w, h, lv_color_black(), LV_OPA_50);
  lv_obj_set_style_border_color(p, C(t.panel_hi), 0);
  lv_obj_set_style_border_width(p, 2, 0);
  lv_obj_set_style_border_side(p, (lv_border_side_t)(LV_BORDER_SIDE_TOP | LV_BORDER_SIDE_LEFT), 0);
  lv_obj_t *q = box(p, -2, -2, w, h, lv_color_black(), LV_OPA_TRANSP);
  lv_obj_set_style_border_color(q, C(t.panel_lo), 0);
  lv_obj_set_style_border_width(q, 2, 0);
  lv_obj_set_style_border_side(q, (lv_border_side_t)(LV_BORDER_SIDE_BOTTOM | LV_BORDER_SIDE_RIGHT), 0);
  return p;
}

// Text whose cells start at y, like the legacy kit's text(x, y): a dot font line starts two pitches above its cells.
inline lv_obj_t *text(lv_obj_t *parent, const fx::DotLook &look, int x, int y, const char *s = "")
{
  lv_obj_t *l = fx::dotLabel(parent, look, s);
  lv_obj_set_pos(l, x, y - 2 * look.p);
  return l;
}

inline void setInk(lv_obj_t *l, lv_color_t ink, bool glow = false, lv_color_t glow_c = lv_color_black())
{
  fx::dotLabelInk(l, ink, glow, glow_c);
}

// Only changes: setting a flag or a style invalidates the object even when nothing changes.
inline void show(lv_obj_t *o, bool on)
{
  if (lv_obj_is_hidden(o) == on) lv_obj_set_hidden(o, !on);
}

inline void bgColor(lv_obj_t *o, lv_color_t c)
{
  if (!lv_color_eq(lv_obj_get_style_bg_color(o, LV_PART_MAIN), c)) lv_obj_set_style_bg_color(o, c, 0);
}

// A text's ink as textLook gives it (color and glow), set only when it changes.
inline void setLook(lv_obj_t *l, const theme::ThemeDef &t, theme::Ink ink)
{
  fx::DotLook k = theme::textLook(t, ink, 2);
  fx::dotLabelInk(l, k.ink, k.glow, k.glow_c);
}

// The big readings' digits (timer, temperature): the theme's, except the C64's, which are the light BASIC wash with a
// dark rim there (its clock digits are the plain BASIC blue).
inline const theme::ThemeDef &readingDigits(const theme::ThemeDef &t)
{
  static const theme::Rgb WASH[] = { theme::rgb(255, 255, 255), theme::rgb(154, 210, 132), theme::rgb(184, 199, 111),
                                     theme::rgb(112, 164, 178) };
  static const theme::Rgb HOT[] = { theme::rgb(184, 105, 98) };
  static theme::ThemeDef c64;
  if (t.digits.face != theme::DigitFace::BasicBlock) return t;
  c64 = t;
  c64.digits = { theme::DigitFace::BasicBlock, WASH, 4, HOT, 1, 4, 0x000000, 2 };
  return c64;
}

// The big readings' digit cells (timer, scoreboard): 70x100 with 12 px between them, per digit face.
inline fx::DigitGeom readingGeom(theme::DigitFace f)
{
  switch (f) {
    case theme::DigitFace::Seg7: return { f, 70, 100, 12, 12 };
    case theme::DigitFace::ChromeBlock: return { f, 9, 98, 0, 10 };
    case theme::DigitFace::FlatBlock: return { f, 23, 100, 0, 13 };
    case theme::DigitFace::BasicBlock: return { f, 9, 98, 0, 10 };
  }
  return { f, 70, 100, 12, 12 };
}

// A text and its look, so it can be aligned again when its text changes.
struct Text {
  lv_obj_t *obj = nullptr;
  fx::DotLook look = {};
  theme::Ink ink = theme::Ink::Ink;
  int x = 0, y = 0;
  int room = 640;  // the widest it may be; a wider text closes up its letters
  enum Align : uint8_t { Left, Right, Center } align = Left;
};

// Made with a glowing ink, so it can take any role later (a label made dim has no glow layer).
inline Text label(lv_obj_t *parent, const theme::ThemeDef &t, theme::Ink ink, int p, int x, int y, Text::Align align = Text::Left)
{
  Text l;
  l.look = theme::textLook(t, theme::Ink::Ink, p);
  l.obj = text(parent, l.look, x, y);
  l.ink = theme::Ink::Ink;
  l.x = x;
  l.y = y;
  l.align = align;
  if (align == Text::Left) l.room = W - x - 8;
  setLook(l.obj, t, ink);
  l.ink = ink;
  return l;
}

inline void setText(Text &l, const theme::ThemeDef &t, const std::string &s, theme::Ink ink)
{
  show(l.obj, !s.empty());
  if (ink != l.ink) {
    fx::DotLook k = theme::textLook(t, ink, l.look.p);
    fx::dotLabelInk(l.obj, k.ink, k.glow, k.glow_c);
    l.ink = ink;
  }
  if (strcmp(lv_label_get_text(fx::dotLabelMain(l.obj)), s.c_str()) == 0) return;
  fx::dotLabelText(l.obj, s.c_str());
  int w = fitText(l.obj, l.look, s.c_str(), l.room);
  if (l.align == Text::Left) return;
  lv_obj_set_x(l.obj, l.align == Text::Right ? l.x - w : l.x - w / 2);
}

inline lv_obj_t *outline(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t c, int width = 1)
{
  lv_obj_t *o = box(parent, x, y, w, h, c, LV_OPA_TRANSP);
  lv_obj_set_style_border_color(o, c, 0);
  lv_obj_set_style_border_width(o, width, 0);
  return o;
}

// A 640x172 RGB565 picture from the legacy renderer (a scene, a pushed picture) behind the native objects.
struct Picture {
  lv_obj_t *img = nullptr;
  lv_image_dsc_t dsc = {};
};

inline void pictureInit(Picture &p, lv_obj_t *parent)
{
  p.dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  p.dsc.header.cf = LV_COLOR_FORMAT_RGB565;
  p.dsc.header.w = W;
  p.dsc.header.h = H;
  p.dsc.header.stride = W * 2;
  p.dsc.data_size = W * H * 2;
  p.img = lv_image_create(parent);
  lv_obj_set_clickable(p.img, false);
  lv_obj_set_hidden(p.img, true);
}

// px: the picture, nullptr hides it. changed: its pixels changed since the last call (only then is it redrawn).
inline void pictureSet(Picture &p, const uint16_t *px, bool changed)
{
  show(p.img, px != nullptr);
  if (!px) return;
  bool first = lv_image_get_src(p.img) != &p.dsc || p.dsc.data != (const uint8_t *)px;
  p.dsc.data = (const uint8_t *)px;
  if (lv_image_get_src(p.img) != &p.dsc) lv_image_set_src(p.img, &p.dsc);
  if (changed || first) lv_obj_invalidate(p.img);
}

}  // namespace ui::screens
