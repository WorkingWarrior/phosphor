#include "digits.h"

#include <cstring>

namespace ui::fx {

namespace {

using theme::DigitFace;
using theme::Rgb;

constexpr int MAX_TEXT = 8;
constexpr int MAX_RUNS = 96;  // "88:88" in the 8x7 faces is about 70
constexpr int GLOW = 2;        // the VFD segments' glow, px

struct State {
  DigitsLook look;
  char text[MAX_TEXT + 1];
  bool hot, off;
};

lv_color_t color(Rgb c) { return lv_color_hex(c); }

// The ramp's color at y of h (top to bottom).
Rgb rampAt(const Rgb *ramp, int n, int y, int h)
{
  int i = h > 0 ? y * n / h : 0;
  return ramp[i < 0 ? 0 : i >= n ? n - 1 : i];
}

void fill(lv_layer_t *layer, const lv_area_t &a, lv_color_t c, int radius = 0)
{
  lv_draw_fill_dsc_t d;
  lv_draw_fill_dsc_init(&d);
  d.color = c;
  d.radius = radius;
  lv_draw_fill(layer, &d, &a);
}

void fillRamp(lv_layer_t *layer, const lv_area_t &a, lv_color_t top, lv_color_t bottom)
{
  lv_draw_fill_dsc_t d;
  lv_draw_fill_dsc_init(&d);
  if (lv_color_eq(top, bottom)) {
    d.color = top;
  } else {
    lv_color_t stops[2] = { top, bottom };
    lv_grad_init_stops(&d.grad, stops, nullptr, nullptr, 2);
    lv_grad_vertical_init(&d.grad);
  }
  lv_draw_fill(layer, &d, &a);
}

lv_area_t area(const lv_area_t &o, const Run &r, int grow, int dx = 0)
{
  lv_area_t a;
  a.x1 = o.x1 + r.x - grow + dx;
  a.y1 = o.y1 + r.y - grow + dx;
  a.x2 = o.x1 + r.x + r.w - 1 + grow + dx;
  a.y2 = o.y1 + r.y + r.h - 1 + grow + dx;
  return a;
}

void draw(lv_obj_t *obj, lv_layer_t *layer, const State &s)
{
  const theme::ThemeDef &t = *s.look.theme;
  const DigitGeom &g = s.look.geom;
  static Run runs[MAX_RUNS];  // LVGL's task only
  int width = 0;
  int n = digitRuns(g, s.text, runs, MAX_RUNS, &width);
  lv_area_t o;
  lv_obj_get_coords(obj, &o);
  if (s.look.centered) o.x1 += (lv_area_get_width(&o) - width) / 2;

  const theme::DigitStyle &ds = t.digits;
  if (g.face == DigitFace::Seg7) {
    const int radius = g.t / 2;
    lv_color_t lit = color(s.off ? t.pal.ink_dim : s.hot ? t.pal.accent : t.pal.ink);
    lv_color_t halo = color(s.hot ? t.pal.accent_glow : t.pal.halo);
    bool glow = t.glow && !s.off;
    for (int i = 0; i < n; i++)
      if (runs[i].kind == RunKind::Ghost && t.ghosts && s.look.ghosts) fill(layer, area(o, runs[i], 0), color(t.pal.ghost), radius);
    for (int i = 0; glow && i < n; i++)
      if (runs[i].kind == RunKind::Lit) fill(layer, area(o, runs[i], GLOW), halo, radius + GLOW);
    for (int i = 0; i < n; i++)
      if (runs[i].kind == RunKind::Lit) fill(layer, area(o, runs[i], 0), lit, radius);
    return;
  }
  if (ds.shadow_dx && !s.off) {
    for (int i = 0; i < n; i++) fill(layer, area(o, runs[i], 0, ds.shadow_dx), color(ds.shadow));
  }
  if (ds.outline && !s.off) {
    for (int i = 0; i < n; i++) fill(layer, area(o, runs[i], ds.outline), lv_color_black());
  }
  const Rgb *ramp = s.hot ? ds.hot : ds.ramp;
  int ramp_n = s.hot ? ds.hot_n : ds.ramp_n;
  Rgb flat = s.off ? t.pal.accent_glow : s.hot ? t.pal.accent : t.pal.ink;
  for (int i = 0; i < n; i++) {
    const Run &r = runs[i];
    lv_area_t a = area(o, r, 0);
    if (!ramp || s.off) {
      fill(layer, a, color(flat));
    } else {
      fillRamp(layer, a, color(rampAt(ramp, ramp_n, r.y, g.h)), color(rampAt(ramp, ramp_n, r.y + r.h - 1, g.h)));
    }
  }
}

void onEvent(lv_event_t *e)
{
  lv_obj_t *obj = (lv_obj_t *)lv_event_get_current_target(e);
  State *s = (State *)lv_obj_get_user_data(obj);
  switch (lv_event_get_code(e)) {
    case LV_EVENT_DRAW_MAIN:
      if (s) draw(obj, lv_event_get_layer(e), *s);
      break;
    case LV_EVENT_REFR_EXT_DRAW_SIZE:
      if (s) {
        const theme::DigitStyle &ds = s->look.theme->digits;
        int ext = s->look.geom.face == DigitFace::Seg7 ? GLOW : ds.shadow_dx + ds.outline;
        lv_event_set_ext_draw_size(e, ext);
      }
      break;
    case LV_EVENT_DELETE:
      lv_free(s);
      lv_obj_set_user_data(obj, nullptr);
      break;
    default:
      break;
  }
}

}  // namespace

lv_obj_t *digits(lv_obj_t *parent, const DigitsLook &look, const char *text)
{
  lv_obj_t *obj = lv_obj_create(parent);
  lv_obj_remove_style_all(obj);
  lv_obj_set_clickable(obj, false);
  lv_obj_set_scrollable(obj, false);
  State *s = (State *)lv_malloc_zeroed(sizeof(State));
  if (s) s->look = look;
  lv_obj_set_user_data(obj, s);
  lv_obj_add_event_cb(obj, onEvent, LV_EVENT_ALL, nullptr);
  lv_obj_refresh_ext_draw_size(obj);
  digitsSet(obj, text);
  return obj;
}

void digitsSet(lv_obj_t *obj, const char *text, bool hot)
{
  State *s = (State *)lv_obj_get_user_data(obj);
  if (!s || (s->hot == hot && strncmp(s->text, text, MAX_TEXT) == 0)) return;
  strncpy(s->text, text, MAX_TEXT);
  s->text[MAX_TEXT] = 0;
  s->hot = hot;
  lv_obj_invalidate(obj);
}

void digitsOff(lv_obj_t *obj, bool off)
{
  State *s = (State *)lv_obj_get_user_data(obj);
  if (!s || s->off == off) return;
  s->off = off;
  lv_obj_invalidate(obj);
}

}  // namespace ui::fx
