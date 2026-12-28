#include "styles.h"

namespace ui::theme {

namespace {

Styles sets_[2];
bool built_[2] = {};
int cur_ = 0;
Id id_ = Id::Vfd;

lv_color_t c(Rgb v) { return lv_color_hex(v); }

void build(Styles &s, const ThemeDef &t)
{
  lv_style_init(&s.surface);
  lv_style_set_bg_color(&s.surface, c(t.pal.surface));
  lv_style_set_bg_opa(&s.surface, LV_OPA_COVER);

  lv_style_init(&s.frame);
  if (t.border_w) {
    lv_style_set_border_color(&s.frame, c(t.border));
    lv_style_set_border_width(&s.frame, t.border_w);
    lv_style_set_border_opa(&s.frame, LV_OPA_COVER);
  }

  lv_style_init(&s.scrim);
  lv_style_set_bg_color(&s.scrim, c(t.pal.surface));
  lv_style_set_bg_opa(&s.scrim, 236);  // a trace of the picture stays (the legacy overlay mixed 236/256 too)

  lv_style_init(&s.panel);
  lv_style_set_bg_color(&s.panel, c(t.pal.surface));
  lv_style_set_bg_opa(&s.panel, LV_OPA_COVER);
  lv_style_set_border_color(&s.panel, c(t.panel_hi));
  lv_style_set_border_width(&s.panel, 2);

  lv_style_init(&s.meter_on);
  lv_style_set_bg_color(&s.meter_on, c(t.pal.accent));
  lv_style_set_bg_opa(&s.meter_on, LV_OPA_COVER);
  lv_style_set_radius(&s.meter_on, t.glow ? 3 : 0);
  lv_style_set_border_width(&s.meter_on, 0);
  if (t.glow) {
    lv_style_set_outline_color(&s.meter_on, c(t.pal.accent_glow));
    lv_style_set_outline_width(&s.meter_on, 1);
  }

  lv_style_init(&s.meter_off);
  lv_style_set_border_color(&s.meter_off, c(t.pal.ghost));
  lv_style_set_border_width(&s.meter_off, 2);
  lv_style_set_radius(&s.meter_off, t.glow ? 3 : 0);
}

void reset(Styles &s)
{
  lv_style_reset(&s.surface);
  lv_style_reset(&s.frame);
  lv_style_reset(&s.scrim);
  lv_style_reset(&s.panel);
  lv_style_reset(&s.meter_on);
  lv_style_reset(&s.meter_off);
}

}  // namespace

const ThemeDef &current() { return def(id_); }
Id currentId() { return id_; }

const Styles &styles()
{
  if (!built_[cur_]) {
    build(sets_[cur_], def(id_));
    built_[cur_] = true;
  }
  return sets_[cur_];
}

void apply(Id id)
{
  int next = cur_ ^ 1;
  if (built_[next]) reset(sets_[next]);
  build(sets_[next], def(id));
  built_[next] = true;
  if (built_[cur_]) {
    reset(sets_[cur_]);
    built_[cur_] = false;
  }
  cur_ = next;
  id_ = id;
}

void apply(const ThemeDef &t)
{
  for (int i = 0; i < COUNT; i++)
    if (&def((Id)i) == &t) return apply((Id)i);
}

lv_color_t inkColor(const ThemeDef &t, Ink ink)
{
  switch (ink) {
    case Ink::Ink: return c(t.pal.ink);
    case Ink::Dim: return c(t.pal.ink_dim);
    case Ink::Accent: return c(t.pal.accent);
    case Ink::Ghost: return c(t.pal.ghost);
  }
  return c(t.pal.ink);
}

fx::DotLook textLook(const ThemeDef &t, Ink ink, int p, int d, bool ghost)
{
  fx::DotLook l = {};
  l.face = (fx::Face)t.text;
  l.p = (uint8_t)p;
  l.d = (uint8_t)(t.dots && d > 0 ? d : p);
  l.ink = inkColor(t, ink);
  l.glow = t.glow && (ink == Ink::Ink || ink == Ink::Accent);
  l.glow_c = c(ink == Ink::Accent ? t.pal.accent_glow : t.pal.halo);
  l.ghost = ghost && t.ghosts;
  l.ghost_c = c(t.pal.ghost);
  l.shadow = t.text_shadow;
  l.shadow_c = lv_color_black();
  return l;
}

}  // namespace ui::theme
