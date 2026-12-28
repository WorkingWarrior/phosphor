#include "sprite.h"

#include <cstring>

namespace ui::fx {

namespace {

struct State {
  const char *const *rows;
  uint8_t n, scale;
  lv_color_t color;
};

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
  lv_draw_fill_dsc_t d;
  lv_draw_fill_dsc_init(&d);
  d.color = s->color;
  for (int r = 0; r < s->n; r++) {
    const char *row = s->rows[r];
    for (int c = 0; row[c]; c++) {
      if (row[c] != '#') continue;
      int e2 = c;
      while (row[e2 + 1] == '#') e2++;
      lv_area_t a = { (int32_t)(o.x1 + c * s->scale), (int32_t)(o.y1 + r * s->scale),
                      (int32_t)(o.x1 + (e2 + 1) * s->scale - 1), (int32_t)(o.y1 + (r + 1) * s->scale - 1) };
      lv_draw_fill(layer, &d, &a);
      c = e2;
    }
  }
}

}  // namespace

lv_obj_t *sprite(lv_obj_t *parent, const char *const *rows, int n, int scale, lv_color_t color)
{
  lv_obj_t *obj = lv_obj_create(parent);
  lv_obj_remove_style_all(obj);
  lv_obj_set_clickable(obj, false);
  lv_obj_set_scrollable(obj, false);
  State *s = (State *)lv_malloc_zeroed(sizeof(State));
  if (s) *s = { rows, (uint8_t)n, (uint8_t)scale, color };
  lv_obj_set_user_data(obj, s);
  lv_obj_add_event_cb(obj, onEvent, LV_EVENT_DRAW_MAIN, nullptr);
  lv_obj_add_event_cb(obj, onEvent, LV_EVENT_DELETE, nullptr);
  lv_obj_set_size(obj, n ? (int32_t)strlen(rows[0]) * scale : 0, n * scale);
  return obj;
}

void spriteColor(lv_obj_t *obj, lv_color_t color)
{
  State *s = (State *)lv_obj_get_user_data(obj);
  if (!s || lv_color_eq(s->color, color)) return;
  s->color = color;
  lv_obj_invalidate(obj);
}

void spriteRows(lv_obj_t *obj, const char *const *rows, int n)
{
  State *s = (State *)lv_obj_get_user_data(obj);
  if (!s || (s->rows == rows && s->n == n)) return;
  s->rows = rows;
  s->n = (uint8_t)n;
  lv_obj_invalidate(obj);
}

}  // namespace ui::fx
