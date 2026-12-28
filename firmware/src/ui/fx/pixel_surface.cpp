#include "pixel_surface.h"

#include <algorithm>

namespace ui::fx {

namespace {

struct Surface {
  Raster raster;
  void *ctx;
  uint16_t *own = nullptr;  // the fallback's buffer, w x h
  lv_image_dsc_t dsc = {};
};

void onEvent(lv_event_t *e)
{
  lv_obj_t *obj = (lv_obj_t *)lv_event_get_current_target(e);
  auto *s = (Surface *)lv_obj_get_user_data(obj);
  if (lv_event_get_code(e) == LV_EVENT_DELETE) {
    lv_free(s->own);
    delete s;
    return;
  }
  // LV_EVENT_DRAW_MAIN, ahead of the base class (LV_EVENT_PREPROCESS): the surface's pixels replace its background,
  // which is never drawn (it is opaque only so that LVGL starts the redraw at this object).
  lv_event_stop_processing(e);
  lv_layer_t *layer = lv_event_get_layer(e);
  lv_area_t co;
  lv_obj_get_coords(obj, &co);
  const lv_area_t &clip = layer->_clip_area;
  const int x1 = std::max(co.x1, clip.x1), y1 = std::max(co.y1, clip.y1);
  const int x2 = std::min(co.x2, clip.x2), y2 = std::min(co.y2, clip.y2);
  if (x1 > x2 || y1 > y2) return;

  // Straight into the layer's buffer when it is RGB565 and every draw task queued before this one is done (with no
  // OS, LVGL runs each task when it is added; one more dispatch drops the finished ones from the list).
  lv_draw_dispatch();
  lv_draw_buf_t *db = layer->draw_buf;
  if (db && db->header.cf == LV_COLOR_FORMAT_RGB565 && !layer->draw_task_head) {
    const int stride = db->header.stride / 2;
    uint16_t *dst = (uint16_t *)db->data + (y1 - layer->buf_area.y1) * stride + (x1 - layer->buf_area.x1);
    s->raster(s->ctx, dst, stride, x1 - co.x1, y1 - co.y1, x2 - co.x1, y2 - co.y1);
    return;
  }
  // Otherwise into the surface's own buffer, drawn as an image.
  const int w = lv_area_get_width(&co), h = lv_area_get_height(&co);
  if (!s->own) {
    s->own = (uint16_t *)lv_malloc((size_t)w * h * 2);
    if (!s->own) return;
    s->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s->dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s->dsc.header.w = w;
    s->dsc.header.h = h;
    s->dsc.header.stride = w * 2;
    s->dsc.data_size = (uint32_t)w * h * 2;
    s->dsc.data = (const uint8_t *)s->own;
  }
  s->raster(s->ctx, s->own + (y1 - co.y1) * w + (x1 - co.x1), w, x1 - co.x1, y1 - co.y1, x2 - co.x1, y2 - co.y1);
  lv_draw_image_dsc_t d;
  lv_draw_image_dsc_init(&d);
  d.src = &s->dsc;
  lv_draw_image(layer, &d, &co);
}

}  // namespace

lv_obj_t *pixelSurface(lv_obj_t *parent, int x, int y, int w, int h, Raster raster, void *ctx)
{
  lv_obj_t *obj = lv_obj_create(parent);
  lv_obj_remove_style_all(obj);
  lv_obj_set_pos(obj, x, y);
  lv_obj_set_size(obj, w, h);
  lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);  // covers its area: LVGL draws nothing under it
  lv_obj_set_clickable(obj, false);
  lv_obj_set_scrollable(obj, false);
  lv_obj_set_user_data(obj, new Surface{ raster, ctx });
  lv_obj_add_event_cb(obj, onEvent, (lv_event_code_t)(LV_EVENT_DRAW_MAIN | LV_EVENT_PREPROCESS), nullptr);
  lv_obj_add_event_cb(obj, onEvent, LV_EVENT_DELETE, nullptr);
  return obj;
}

void pixelSurfaceChanged(lv_obj_t *obj) { lv_obj_invalidate(obj); }

}  // namespace ui::fx
