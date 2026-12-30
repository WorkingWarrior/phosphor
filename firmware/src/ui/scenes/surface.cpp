#ifdef BOARD_TOUCH349
#include "surface.h"

namespace surface {
static ui::fx::Canvas cur = { nullptr, W, H, W };
void set(uint16_t *px) { cur.px = px; }
uint16_t *pixels() { return cur.px; }
const ui::fx::Canvas &canvas() { return cur; }
void clip(int x0, int y0, int x1, int y1) { cur = ui::fx::canvasClip({ cur.px, W, H, W }, x0, y0, x1, y1); }
void noClip() { cur = { cur.px, W, H, W }; }
void clear(uint16_t color) { ui::fx::canvasClear({ cur.px, W, H, W }, color); }
}  // namespace surface
#endif
