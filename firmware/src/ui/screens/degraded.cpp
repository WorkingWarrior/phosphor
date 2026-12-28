#include "degraded.h"

#include <string>

#include "../fx/canvas_text.h"
#include "../fx/text_fit.h"

namespace ui::screens {

namespace {

constexpr int W = 640, H = 172;

uint16_t to565(theme::Rgb c) { return (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F)); }

struct Pen {
  fx::Canvas c;
  fx::Face face;
  bool glow;
};

Pen begin(uint16_t *cv, const theme::ThemeDef &t)
{
  Pen p{ { cv, W, H, W }, (fx::Face)t.text, t.glow };
  fx::canvasFill(p.c, 0, 0, W, H, to565(t.pal.surface));
  return p;
}

// The legacy kit's three inks: lit (ink, halo glow), hot (accent, its glow) and dim (no glow).
void lit(const Pen &p, const theme::ThemeDef &t, const char *s, int x, int y, int px)
{
  fx::canvasText(p.c, p.face, s, x, y, px, px, to565(t.pal.ink), p.glow, to565(t.pal.halo));
}
void hot(const Pen &p, const theme::ThemeDef &t, const char *s, int x, int y, int px)
{
  fx::canvasText(p.c, p.face, s, x, y, px, px, to565(t.pal.accent), p.glow, to565(t.pal.accent_glow));
}
void dim(const Pen &p, const theme::ThemeDef &t, const char *s, int x, int y, int px)
{
  fx::canvasText(p.c, p.face, s, x, y, px, px, to565(t.pal.ink_dim));
}

}  // namespace

void degradedPage(uint16_t *cv, const theme::ThemeDef &t, const char *title, const char *text, const char *hint)
{
  Pen p = begin(cv, t);
  int top = 14;
  if (title && *title) {
    hot(p, t, title, 20, 12, 2);
    fx::canvasFill(p.c, 20, 36, W - 40, 1, to565(t.pal.ink_dim));
    top = 46;
  }
  fx::TextFit fit = fx::fitText(p.face, text, W - 40, 148 - top, 4, 1);
  int lh = (fx::glyphSet(p.face).h + 4) * fit.p;
  int y = top;
  for (const std::string &line : fit.lines) {
    lit(p, t, line.c_str(), 20, y + 2 * fit.p, fit.p);
    y += lh;
  }
  if (hint && *hint) dim(p, t, hint, 20, 156, 1);
}

void degradedClock(uint16_t *cv, const theme::ThemeDef &t, const char *time, const char *date)
{
  Pen p = begin(cv, t);
  lit(p, t, time, 20, 40, 8);
  dim(p, t, date, 20, 130, 2);
}

}  // namespace ui::screens
