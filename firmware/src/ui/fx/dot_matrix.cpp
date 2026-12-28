#include "dot_matrix.h"

#include <cstring>

namespace ui::fx {

namespace {

struct State {
  DotMatrixLook look;
  uint16_t *cells;
  uint16_t *px;  // the canvas buffer, cols * pitch x rows * pitch
  int w, h;
  const uint16_t *back;  // the backdrop at the matrix's corner (nullptr: the surface color), back_stride px a row
  int back_stride;
};

// The buffer from the cells inside cells c0..c1, r0..r1 (and the glow of their neighbors reaching in). Each pixel row is
// built in an internal-RAM line and copied to the PSRAM buffer in one go (single 16-bit stores to PSRAM cost several
// times more).
void paint(State *s, int c0, int r0, int c1, int r1)
{
  static uint16_t line[640];
  const DotMatrixLook &k = s->look;
  const int p = k.pitch, d = k.dot;
  int x0 = c0 * p, x1 = (c1 + 1) * p;
  if (x1 > s->w) x1 = s->w;
  if (x1 > (int)(sizeof(line) / sizeof(line[0]))) x1 = sizeof(line) / sizeof(line[0]);
  int ca = c0 > 0 ? c0 - 1 : 0, cb = c1 + 1 < k.cols ? c1 + 1 : k.cols - 1;
  for (int y = r0 * p; y < (r1 + 1) * p && y < s->h; y++) {
    if (s->back) memcpy(line + x0, s->back + y * s->back_stride + x0, (size_t)(x1 - x0) * sizeof(uint16_t));
    else for (int x = x0; x < x1; x++) line[x] = k.surface;
    // Glows: the cells whose glow square (a pixel round the dot) covers this row.
    for (int r = (y - d) / p; r <= (y + 1) / p; r++) {
      if (r < 0 || r >= k.rows || y < r * p - 1 || y > r * p + d) continue;
      const uint16_t *row = s->cells + r * k.cols;
      for (int c = ca; c <= cb; c++) {
        uint16_t v = row[c];
        int g = !v ? -1 : v == k.glow_key[0] ? 0 : v == k.glow_key[1] ? 1 : -1;
        if (g < 0) continue;
        int xa = c * p - 1 < x0 ? x0 : c * p - 1, xb = c * p + d + 1 > x1 ? x1 : c * p + d + 1;
        for (int x = xa; x < xb; x++) line[x] = k.glow[g];
      }
    }
    // Dots: this row's cells, where the row crosses their dot.
    int r = y / p;
    if (y - r * p < d) {
      const uint16_t *row = s->cells + r * k.cols;
      for (int c = c0; c <= c1; c++) {
        if (!row[c] && s->back) continue;  // over a backdrop an unlit dot is not drawn
        uint16_t v = row[c] ? row[c] : k.unlit;
        int xb = c * p + d > x1 ? x1 : c * p + d;
        for (int x = c * p; x < xb; x++) line[x] = v;
      }
    }
    memcpy(s->px + y * s->w + x0, line + x0, (size_t)(x1 - x0) * sizeof(uint16_t));
  }
}

void paintAll(State *s) { paint(s, 0, 0, s->look.cols - 1, s->look.rows - 1); }

void deleteCb(lv_event_t *e)
{
  auto *s = (State *)lv_obj_get_user_data(lv_event_get_current_target_obj(e));
  lv_free(s->px);
  lv_free(s->cells);
  lv_free(s);
}

}  // namespace

lv_obj_t *dotMatrix(lv_obj_t *parent, const DotMatrixLook &look)
{
  auto *s = (State *)lv_malloc_zeroed(sizeof(State));
  LV_ASSERT_MALLOC(s);
  s->look = look;
  s->w = look.cols * look.pitch;
  s->h = look.rows * look.pitch;
  s->cells = (uint16_t *)lv_malloc_zeroed((size_t)look.cols * look.rows * sizeof(uint16_t));
  s->px = (uint16_t *)lv_malloc((size_t)s->w * s->h * sizeof(uint16_t));
  LV_ASSERT_MALLOC(s->cells);
  LV_ASSERT_MALLOC(s->px);
  paintAll(s);

  lv_obj_t *obj = lv_canvas_create(parent);
  lv_obj_set_clickable(obj, false);
  lv_canvas_set_buffer(obj, s->px, s->w, s->h, LV_COLOR_FORMAT_RGB565);
  lv_obj_set_user_data(obj, s);
  lv_obj_add_event_cb(obj, deleteCb, LV_EVENT_DELETE, nullptr);
  return obj;
}

void dotMatrixLook(lv_obj_t *obj, uint16_t unlit, const uint16_t glow_key[2], const uint16_t glow[2])
{
  auto *s = (State *)lv_obj_get_user_data(obj);
  DotMatrixLook &k = s->look;
  if (k.unlit == unlit && memcmp(k.glow_key, glow_key, sizeof(k.glow_key)) == 0 && memcmp(k.glow, glow, sizeof(k.glow)) == 0)
    return;
  k.unlit = unlit;
  memcpy(k.glow_key, glow_key, sizeof(k.glow_key));
  memcpy(k.glow, glow, sizeof(k.glow));
  paintAll(s);
  lv_obj_invalidate(obj);
}

void dotMatrixBackdrop(lv_obj_t *obj, const uint16_t *px, int stride, bool changed)
{
  auto *s = (State *)lv_obj_get_user_data(obj);
  if (s->back == px && s->back_stride == stride && !changed) return;
  s->back = px;
  s->back_stride = stride;
  paintAll(s);
  lv_obj_invalidate(obj);
}

void dotMatrixSet(lv_obj_t *obj, const uint16_t *cells)
{
  auto *s = (State *)lv_obj_get_user_data(obj);
  const DotMatrixLook &k = s->look;
  int c0 = k.cols, c1 = -1, r0 = k.rows, r1 = -1;
  for (int r = 0; r < k.rows; r++) {
    const uint16_t *a = s->cells + r * k.cols, *b = cells + r * k.cols;
    if (memcmp(a, b, k.cols * sizeof(uint16_t)) == 0) continue;
    for (int c = 0; c < k.cols; c++) {
      if (a[c] == b[c]) continue;
      if (c < c0) c0 = c;
      if (c > c1) c1 = c;
    }
    if (r < r0) r0 = r;
    r1 = r;
  }
  if (r1 < 0) return;
  memcpy(s->cells, cells, (size_t)k.cols * k.rows * sizeof(uint16_t));
  // The changed cells and one around them: a glow reaches a pixel into its neighbors.
  c0 = c0 > 0 ? c0 - 1 : 0;
  r0 = r0 > 0 ? r0 - 1 : 0;
  c1 = c1 + 1 < k.cols ? c1 + 1 : k.cols - 1;
  r1 = r1 + 1 < k.rows ? r1 + 1 : k.rows - 1;
  paint(s, c0, r0, c1, r1);
  lv_area_t o;
  lv_obj_get_coords(obj, &o);
  lv_area_t a = { o.x1 + c0 * k.pitch, o.y1 + r0 * k.pitch, o.x1 + (c1 + 1) * k.pitch - 1, o.y1 + (r1 + 1) * k.pitch - 1 };
  lv_obj_invalidate_area(obj, &a);
}

}  // namespace ui::fx
