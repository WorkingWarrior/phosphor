#include "runner_screen.h"

#include <cstring>

#include "../fx/dot_label.h"
#include "kit.h"

namespace ui::screens {

namespace {


// The HUD and panel colors per theme (the legacy game's own): the VFD's inks, white on the machines.
using Pal = theme::RunnerLook;

constexpr int PANEL_X = 156, PANEL_W = 328;  // clears the score and the best score at the top left (they end at x 152)

struct Line {
  lv_obj_t *obj = nullptr;
  fx::DotLook look = {};
  int p = 2;  // the pitch it was asked for; a text too wide for the panel takes a smaller one
  int y = 0;
};

}  // namespace

struct RunnerScreen {
  const theme::ThemeDef *t = nullptr;  // the theme it was built for
  lv_obj_t *root = nullptr, *surface = nullptr;
  Line score, hi, zone;
  lv_obj_t *ready = nullptr, *dead = nullptr;
  Line r_title, r_1, r_2, d_title, d_1, d_2;
};

namespace {

// A text in the given role's dot look, in the theme's runner color for it (the legacy game's own colors).
Line line(lv_obj_t *parent, const theme::ThemeDef &t, theme::Ink ink, theme::Rgb color, int p, int x, int y)
{
  Line l;
  l.look = theme::textLook(t, ink, p);
  l.look.ink = C(color);
  l.obj = text(parent, l.look, x, y);
  l.p = p;
  l.y = y;
  return l;
}

void setLeft(Line &l, const std::string &s)
{
  show(l.obj, !s.empty());
  if (strcmp(lv_label_get_text(fx::dotLabelMain(l.obj)), s.c_str()) == 0) return;
  fx::dotLabelText(l.obj, s.c_str());
  fitText(l.obj, l.look, s.c_str(), PANEL_X - 24);  // clear of the panel (the machines' fonts are wider)
}

// Centered in the panel, at the largest pitch up to the asked one that fits in it (the machines' fonts and the longer
// translations are wider than the English title the panel was sized for). Same text and pitch: nothing to do.
void setCentered(Line &l, const std::string &s)
{
  show(l.obj, !s.empty());
  if (s.empty() || strcmp(lv_label_get_text(fx::dotLabelMain(l.obj)), s.c_str()) == 0) return;
  fx::DotLook k = l.look;
  for (k.p = l.p; k.p > 2 && fx::dotTextWidth(k, s.c_str()) > PANEL_W - 16; k.p--) {}
  if (k.p != l.look.p) {  // the pitch is fixed when a dot label is made
    lv_obj_t *parent = lv_obj_get_parent(l.obj);
    lv_obj_delete(l.obj);
    l.look = k;
    l.obj = text(parent, l.look, 0, 0);
  }
  fx::dotLabelText(l.obj, s.c_str());
  int w = fitText(l.obj, l.look, s.c_str(), PANEL_W - 8);
  // as text() places it, a smaller title lower by half the height it lost (7 dot rows)
  lv_obj_set_pos(l.obj, W / 2 - w / 2, l.y - 2 * l.look.p + (l.p - l.look.p) * 7 / 2);
}

// A dark box behind the messages, so they read over the copper sky and the clouds: a 2 px frame in the edge color.
lv_obj_t *panel(lv_obj_t *parent, int y0, int y1, const Pal &c)
{
  lv_obj_t *o = box(parent, PANEL_X, y0, PANEL_W, y1 - y0, C(c.fill));
  lv_obj_set_style_border_color(o, C(c.edge), 0);
  lv_obj_set_style_border_width(o, 2, 0);
  return o;
}

}  // namespace

RunnerScreen *runnerCreate(lv_obj_t *parent, const theme::ThemeDef &t, const RunnerArt &art)
{
  const Pal &c = t.looks->runner;
  auto *s = new RunnerScreen;
  s->t = &t;
  s->root = box(parent, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
  s->surface = fx::pixelSurface(s->root, 0, 0, W, H, art.raster, art.ctx);
  // top left: nothing that comes at the runner ever flies there
  s->score = line(s->root, t, theme::Ink::Ink, c.score, 4, 20, 14);
  s->hi = line(s->root, t, theme::Ink::Dim, c.dim, 2, 20, 46);
  s->zone = line(s->root, t, theme::Ink::Dim, c.dim, 2, 20, 66);
  // the panels' texts are children of the screen, not of the bordered boxes (no border offset to undo)
  s->ready = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
  panel(s->ready, 28, 138, c);
  s->r_title = line(s->ready, t, theme::Ink::Ink, c.lit, 5, 0, 40);
  s->r_1 = line(s->ready, t, theme::Ink::Accent, c.hot, 2, 0, 86);
  s->r_2 = line(s->ready, t, theme::Ink::Accent, c.hot, 2, 0, 108);
  s->dead = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
  panel(s->dead, 24, 136, c);
  s->d_title = line(s->dead, t, theme::Ink::Accent, c.hot, 5, 0, 36);
  s->d_1 = line(s->dead, t, theme::Ink::Ink, c.lit, 3, 0, 82);
  s->d_2 = line(s->dead, t, theme::Ink::Accent, c.hot, 2, 0, 112);
  show(s->ready, false);
  show(s->dead, false);
  if (t.border_w) {  // the machine's frame (the game covers the whole strip)
    lv_obj_t *f = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
    lv_obj_add_style(f, &theme::styles().frame, 0);
  }
  return s;
}

void runnerUpdate(RunnerScreen *s, const model::RunnerView &v)
{
  if (v.world_moved) fx::pixelSurfaceChanged(s->surface);
  setLeft(s->score, v.score);
  setLeft(s->hi, v.hi);
  setLeft(s->zone, v.zone);
  show(s->ready, v.panel == model::RunnerView::Panel::Ready);
  show(s->dead, v.panel == model::RunnerView::Panel::Dead);
  if (v.panel == model::RunnerView::Panel::Ready) {
    setCentered(s->r_title, v.title);
    setCentered(s->r_1, v.line1);
    setCentered(s->r_2, v.line2);
  } else if (v.panel == model::RunnerView::Panel::Dead) {
    setCentered(s->d_title, v.title);
    setCentered(s->d_1, v.line1);
    setCentered(s->d_2, v.line2);
  }
}

void runnerDelete(RunnerScreen *s)
{
  if (!s) return;
  lv_obj_delete(s->root);
  delete s;
}

}  // namespace ui::screens
