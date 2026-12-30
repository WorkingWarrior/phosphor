#include "crt_transition.h"

#include <algorithm>
#include <math.h>

namespace ui::fx::crt {
namespace {

float easeOutQuart(float t)
{
  float u = 1 - t;
  return 1 - u * u * u * u;
}

// w = 0 gives a, 256 gives b.
uint16_t mix565(uint16_t a, uint16_t b, int w)
{
  int r = (a >> 11) + ((((b >> 11) - (a >> 11)) * w) >> 8);
  int g = ((a >> 5) & 63) + (((((b >> 5) & 63) - ((a >> 5) & 63)) * w) >> 8);
  int bl = (a & 31) + ((((b & 31) - (a & 31)) * w) >> 8);
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

void fill(uint16_t *p, uint16_t c, int n) { std::fill(p, p + n, c); }

// t 0..1: the picture squeezed to a band of rows around the middle, heating toward ink as it narrows (1: a 2 px line).
void squeeze(uint16_t *dst, const uint16_t *src, int w, int h, float t, uint16_t bg, uint16_t ink)
{
  int band = std::max(2, (int)lroundf(h * (1 - t)));
  int glow = (int)(t * t * 256);
  int top = (h - band) / 2;
  fill(dst, bg, w * h);
  for (int y = 0; y < band; y++) {
    const uint16_t *row = src + ((y * h) / band) * w;
    uint16_t *out = dst + (top + y) * w;
    for (int x = 0; x < w; x++) out[x] = mix565(row[x], ink, glow);
  }
}

// The 2 px line, line_w wide, centered.
void line(uint16_t *dst, int w, int h, int line_w, uint16_t bg, uint16_t ink)
{
  fill(dst, bg, w * h);
  line_w = std::clamp(line_w, 0, w);
  int x0 = (w - line_w) / 2;
  for (int y = h / 2 - 1; y <= h / 2; y++) fill(dst + y * w + x0, ink, line_w);
}

}  // namespace

void draw(Kind kind, int i, const uint16_t *picture, uint16_t *dst, int w, int h, uint16_t bg, uint16_t ink)
{
  i = std::clamp(i, 0, FRAMES - 1);
  if (kind == Kind::Collapse) {
    if (i < SQUEEZE_FRAMES) {
      squeeze(dst, picture, w, h, easeOutQuart((float)(i + 1) / SQUEEZE_FRAMES), bg, ink);
    } else {
      float t = easeOutQuart((float)(i - SQUEEZE_FRAMES + 1) / SHRINK_FRAMES);
      line(dst, w, h, std::max(6, (int)lroundf(w * (1 - t))), bg, ink);
    }
    return;
  }
  // Unfold: the dot, the line widening, then the picture opening out of it.
  if (i == 0) {
    line(dst, w, h, 6, bg, ink);
  } else if (i <= SHRINK_FRAMES) {
    line(dst, w, h, std::max(6, (int)lroundf(w * easeOutQuart((float)i / SHRINK_FRAMES))), bg, ink);
  } else {
    int f = FRAMES - i;  // SQUEEZE_FRAMES - 1 .. 1
    squeeze(dst, picture, w, h, 1 - easeOutQuart(1 - (float)f / SQUEEZE_FRAMES), bg, ink);
  }
}

}  // namespace ui::fx::crt
