#include "visualizer.h"

#include <cmath>
#include <cstring>

namespace ui::fx {

namespace {

// The legacy geometry (RadioFace.cpp) moved to the box's corner: the bands start 1 px in, the cells' tops 4 px down.
constexpr int X0 = 1, TOP = 4, BOT = 91, W = 196, PITCH = 14, ROW = 9, BASE = 85;
constexpr int VU_W = 94, VU_PITCH = 101, VU_PY = 106, VU_R = 80;
constexpr float VU_A = 0.56f;  // half the needle's swing, radians

struct State {
  VisColors c;
  VisFrame f;
  lv_obj_t *labels[4];  // VU L, VU R
};

void fill(lv_layer_t *layer, const lv_area_t &o, int x, int y, int w, int h, lv_color_t color)
{
  lv_draw_fill_dsc_t d;
  lv_draw_fill_dsc_init(&d);
  d.color = color;
  lv_area_t a = { o.x1 + x, o.y1 + y, o.x1 + x + w - 1, o.y1 + y + h - 1 };
  lv_draw_fill(layer, &d, &a);
}

void frame(lv_layer_t *layer, const lv_area_t &o, int x, int y, int w, int h, lv_color_t color)
{
  fill(layer, o, x, y, w, 1, color);
  fill(layer, o, x, y + h - 1, w, 1, color);
  fill(layer, o, x, y, 1, h, color);
  fill(layer, o, x + w - 1, y, 1, h, color);
}

void line(lv_layer_t *layer, const lv_area_t &o, float x0, float y0, float x1, float y1, int width, lv_color_t color,
          int dash = 0, int gap = 0)
{
  lv_draw_line_dsc_t d;
  lv_draw_line_dsc_init(&d);
  d.color = color;
  d.width = width;
  d.dash_width = dash;
  d.dash_gap = gap;
  d.p1.x = (lv_value_precise_t)(o.x1 + x0);
  d.p1.y = (lv_value_precise_t)(o.y1 + y0);
  d.p2.x = (lv_value_precise_t)(o.x1 + x1);
  d.p2.y = (lv_value_precise_t)(o.y1 + y1);
  lv_draw_line(layer, &d);
}

// One band cell, lit (with its glow), hot or unlit.
void cell(lv_layer_t *layer, const lv_area_t &o, const VisColors &c, int x, int y, bool on, bool hot)
{
  if (on) fill(layer, o, x - 1, y - 1, 13, 8, hot ? c.hot_glow : c.halo);
  fill(layer, o, x, y, 11, 6, on ? (hot ? c.hot : c.lit) : c.ghost);
}

void bars(lv_layer_t *layer, const lv_area_t &o, const State *s)
{
  for (int i = 0; i < VIS_BANDS; i++) {
    int x = X0 + i * PITCH;
    for (int r = 0; r < 10; r++) {
      bool on = r < s->f.level[i], peak = s->f.peak[i] && r == s->f.peak[i] - 1 && !on, hot = r >= 8;
      int y = BASE - r * ROW;
      if (peak) {
        fill(layer, o, x - 1, y - 1, 13, 8, s->c.hot_glow);
        fill(layer, o, x, y, 11, 6, s->c.hot);
      } else {
        cell(layer, o, s->c, x, y, on, hot);
      }
    }
  }
}

// Only the tops: the level as one lit cell, the falling peak above it, the rest of the column a thin guide.
void peaks(lv_layer_t *layer, const lv_area_t &o, const State *s)
{
  for (int i = 0; i < VIS_BANDS; i++) {
    int x = X0 + i * PITCH, l = s->f.level[i], pk = s->f.peak[i];
    fill(layer, o, x + 5, TOP, 1, BOT - TOP, s->c.ghost);
    if (l) cell(layer, o, s->c, x, BASE - (l - 1) * ROW, true, false);
    if (pk && pk > l) {
      int y = BASE - (pk - 1) * ROW + 2;
      fill(layer, o, x - 1, y - 1, 13, 4, s->c.hot_glow);
      fill(layer, o, x, y, 11, 2, s->c.hot);
    }
  }
}

// Bars growing both ways from the middle line.
void mirror(lv_layer_t *layer, const lv_area_t &o, const State *s)
{
  fill(layer, o, X0, 47, W - 1, 1, s->c.ghost);
  for (int i = 0; i < VIS_BANDS; i++) {
    int x = X0 + i * PITCH, n = (s->f.level[i] + 1) / 2;
    for (int r = 0; r < 5; r++) {
      bool on = r < n, hot = r >= 4;
      cell(layer, o, s->c, x, 40 - r * ROW, on, hot);
      cell(layer, o, s->c, x, 50 + r * ROW, on, hot);
    }
  }
}

// Two analog meters, left and right channel; the needle's pivot is below the box, so it starts at the box's bottom.
void vu(lv_layer_t *layer, const lv_area_t &o, const State *s)
{
  for (int ch = 0; ch < 2; ch++) {
    int x = X0 + ch * VU_PITCH;
    float cx = x + VU_W / 2;
    if (s->c.frames) frame(layer, o, x, 0, VU_W, BOT - TOP + 6, s->c.ghost);
    for (int k = 0; k <= 10; k++) {  // the scale: the last three marks are the red zone
      float a = -VU_A + 2 * VU_A * k / 10, sn = sinf(a), cs = cosf(a);
      bool hot = k >= 8, major = k % 5 == 0 || hot;
      float r0 = VU_R + (major ? 1 : 3), r1 = VU_R + 7;
      line(layer, o, cx + sn * r0, VU_PY - cs * r0, cx + sn * r1, VU_PY - cs * r1, major ? 2 : 1, hot ? s->c.hot : s->c.dim);
    }
    // The arc under the marks, its last fifth hot. LVGL's angles run clockwise from 3 o'clock.
    const float deg = 180.0f / (float)M_PI, a0 = 270 - VU_A * deg, a1 = 270 + VU_A * deg, ah = 270 + 0.6f * VU_A * deg;
    lv_draw_arc_dsc_t ad;
    lv_draw_arc_dsc_init(&ad);
    ad.center = { (int32_t)(o.x1 + cx), (int32_t)(o.y1 + VU_PY) };
    ad.radius = VU_R + 1;
    ad.width = 1;
    ad.color = s->c.dim;
    ad.start_angle = (lv_value_precise_t)a0;
    ad.end_angle = (lv_value_precise_t)ah;
    lv_draw_arc(layer, &ad);
    ad.color = s->c.hot;
    ad.start_angle = (lv_value_precise_t)ah;
    ad.end_angle = (lv_value_precise_t)a1;
    lv_draw_arc(layer, &ad);
    float n = s->f.needle[ch], a = -VU_A + 2 * VU_A * n, sn = sinf(a), cs = cosf(a);
    float ex = cx + sn * (VU_R + 5), ey = VU_PY - cs * (VU_R + 5);
    float t0 = (VU_PY - (BOT + 1)) / (VU_PY - ey), sx = cx + (ex - cx) * t0;
    line(layer, o, sx, BOT + 1, ex, ey, 4, s->c.halo);
    line(layer, o, sx, BOT + 1, ex, ey, 2, n > 0.8f ? s->c.hot : s->c.lit);
  }
}

// The oscilloscope: the wave over a dotted graticule.
void scope(lv_layer_t *layer, const lv_area_t &o, const State *s)
{
  const int mid = (TOP + BOT) / 2;
  if (s->c.frames) frame(layer, o, X0, 0, W - 1, BOT - TOP + 6, s->c.ghost);
  line(layer, o, X0 + 4, mid, X0 + W - 5, mid, 1, s->c.dim, 1, 3);
  line(layer, o, X0 + 4, mid - 22, X0 + W - 5, mid - 22, 1, s->c.ghost, 1, 3);
  line(layer, o, X0 + 4, mid + 22, X0 + W - 5, mid + 22, 1, s->c.ghost, 1, 3);
  for (int k = 1; k < 4; k++) line(layer, o, X0 + k * W / 4, TOP, X0 + k * W / 4, BOT - 1, 1, s->c.ghost, 1, 3);
  for (int pass = 0; pass < 2; pass++) {
    int prev = mid - s->f.trace[0] * 40 / 100;
    for (int i = 1; i < VIS_TRACE; i++) {
      int x0 = X0 + 2 + (i - 1) * (W - 5) / (VIS_TRACE - 1), x1 = X0 + 2 + i * (W - 5) / (VIS_TRACE - 1);
      int y = mid - s->f.trace[i] * 40 / 100, ya = prev < y ? prev : y, yb = prev < y ? y : prev;
      if (pass == 0) fill(layer, o, x0 - 1, ya - 1, x1 - x0 + 3, yb - ya + 4, s->c.halo);
      else fill(layer, o, x0, ya, x1 - x0 + 1, yb - ya + 2, s->c.lit);
      prev = y;
    }
  }
}

void onEvent(lv_event_t *e)
{
  lv_obj_t *obj = (lv_obj_t *)lv_event_get_current_target(e);
  State *s = (State *)lv_obj_get_user_data(obj);
  if (lv_event_get_code(e) == LV_EVENT_DELETE) {
    lv_free(s);
    lv_obj_set_user_data(obj, nullptr);
    return;
  }
  if (!s) return;
  lv_layer_t *layer = lv_event_get_layer(e);
  lv_area_t o;
  lv_obj_get_coords(obj, &o);
  switch (s->f.look) {
    case VisLook::Bars: bars(layer, o, s); break;
    case VisLook::Peaks: peaks(layer, o, s); break;
    case VisLook::Mirror: mirror(layer, o, s); break;
    case VisLook::Vu: vu(layer, o, s); break;
    case VisLook::Scope: scope(layer, o, s); break;
  }
}

// What the look shows changed (the VU needles to a tenth of a degree or so).
bool differs(const VisFrame &a, const VisFrame &b)
{
  if (a.look != b.look) return true;
  switch (a.look) {
    case VisLook::Vu:
      for (int c = 0; c < 2; c++)
        if (lroundf(a.needle[c] * 400) != lroundf(b.needle[c] * 400)) return true;
      return false;
    case VisLook::Scope: return memcmp(a.trace, b.trace, sizeof(a.trace)) != 0;
    default: return memcmp(a.level, b.level, sizeof(a.level)) != 0 || memcmp(a.peak, b.peak, sizeof(a.peak)) != 0;
  }
}

}  // namespace

lv_obj_t *visualizer(lv_obj_t *parent, const VisColors &colors)
{
  lv_obj_t *obj = lv_obj_create(parent);
  lv_obj_remove_style_all(obj);
  lv_obj_set_clickable(obj, false);
  lv_obj_set_scrollable(obj, false);
  lv_obj_set_size(obj, VIS_W, VIS_H);
  State *s = (State *)lv_malloc_zeroed(sizeof(State));
  LV_ASSERT_MALLOC(s);
  s->c = colors;
  for (int i = 0; i < 4; i++) {
    bool letter = i % 2;
    s->labels[i] = dotLabel(obj, letter ? colors.label_dim : colors.label, letter ? (i == 1 ? "L" : "R") : "VU");
    int x = X0 + (i / 2) * VU_PITCH + (letter ? VU_W - 16 : 6);
    lv_obj_set_pos(s->labels[i], x, BOT - 14 - 2 * colors.label.p);
    lv_obj_set_hidden(s->labels[i], true);
  }
  lv_obj_set_user_data(obj, s);
  lv_obj_add_event_cb(obj, onEvent, LV_EVENT_DRAW_MAIN, nullptr);
  lv_obj_add_event_cb(obj, onEvent, LV_EVENT_DELETE, nullptr);
  return obj;
}

void visualizerSet(lv_obj_t *obj, const VisFrame &frame)
{
  State *s = (State *)lv_obj_get_user_data(obj);
  if (!s || !differs(s->f, frame)) return;
  if (s->f.look != frame.look || !lv_obj_is_hidden(s->labels[0]) != (frame.look == VisLook::Vu))
    for (lv_obj_t *l : s->labels) lv_obj_set_hidden(l, frame.look != VisLook::Vu);
  s->f = frame;
  lv_obj_invalidate(obj);
}

}  // namespace ui::fx
