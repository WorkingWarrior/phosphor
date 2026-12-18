#include "tool_screen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "../fx/digits.h"
#include "../fx/dot_label.h"
#include "kit.h"

namespace ui::screens {

using theme::Ink;
using Kind = model::ToolView::Kind;

namespace {

// A filled ellipse the size of its object, in its bg color (the object's own background stays transparent): row spans
// with lv_draw_fill in LV_EVENT_DRAW_MAIN.
void ellipseDraw(lv_event_t *e)
{
  lv_obj_t *o = (lv_obj_t *)lv_event_get_current_target(e);
  lv_layer_t *layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  int rx = (lv_area_get_width(&a) - 1) / 2, ry = (lv_area_get_height(&a) - 1) / 2;
  int cx = a.x1 + rx, cy = a.y1 + ry;
  lv_draw_fill_dsc_t d;
  lv_draw_fill_dsc_init(&d);
  d.color = lv_obj_get_style_bg_color(o, LV_PART_MAIN);
  if (ry < 1) {
    lv_area_t r = { cx - rx, cy, cx + rx, cy };
    lv_draw_fill(layer, &d, &r);
    return;
  }
  int top = -ry;  // rows of the same width go out as one fill
  int prev = -1;
  for (int dy = -ry; dy <= ry + 1; dy++) {
    int dx = -1;
    if (dy <= ry) {
      float f = 1.0f - (float)(dy * dy) / (float)(ry * ry);
      dx = (int)(rx * sqrtf(f < 0 ? 0 : f) + 0.5f);
    }
    if (dx != prev) {
      if (prev >= 0) {
        lv_area_t r = { cx - prev, cy + top, cx + prev, cy + dy - 1 };
        lv_draw_fill(layer, &d, &r);
      }
      prev = dx;
      top = dy;
    }
  }
}

lv_obj_t *ellipse(lv_obj_t *parent, lv_color_t c)
{
  lv_obj_t *o = box(parent, 0, 0, 1, 1, c, LV_OPA_TRANSP);
  lv_obj_add_event_cb(o, ellipseDraw, LV_EVENT_DRAW_MAIN, nullptr);
  return o;
}

// Centre (cx, cy), radii (rx, ry): only on a change.
void ellipseAt(lv_obj_t *o, int cx, int cy, int rx, int ry)
{
  int x = cx - rx, y = cy - ry, w = 2 * rx + 1, h = 2 * ry + 1;
  setPos(o, x, y);
  setSize(o, w, h);
}

// A text and its look, so it can be aligned again when its text changes.
struct Text {
  lv_obj_t *obj = nullptr;
  fx::DotLook look = {};
  Ink ink = Ink::Ink;
  int x = 0, y = 0;
  int room = 640;  // the widest it may be; a wider text closes up its letters
  enum Align : uint8_t { Left, Right, Center } align = Left;
};

// Made with a glowing ink, so it can take any role later (a label made dim has no glow layer).
Text label(lv_obj_t *parent, const theme::ThemeDef &t, Ink ink, int p, int x, int y, Text::Align align = Text::Left)
{
  Text l;
  l.look = theme::textLook(t, Ink::Ink, p);
  l.obj = text(parent, l.look, x, y);
  l.ink = Ink::Ink;
  l.x = x;
  l.y = y;
  l.align = align;
  if (align == Text::Left) l.room = W - x - 8;
  setLook(l.obj, t, ink);
  l.ink = ink;
  return l;
}

void setText(Text &l, const theme::ThemeDef &t, const std::string &s, Ink ink)
{
  show(l.obj, !s.empty());
  if (ink != l.ink) {
    fx::DotLook k = theme::textLook(t, ink, l.look.p);
    fx::dotLabelInk(l.obj, k.ink, k.glow, k.glow_c);
    l.ink = ink;
  }
  if (strcmp(lv_label_get_text(fx::dotLabelMain(l.obj)), s.c_str()) == 0) return;
  fx::dotLabelText(l.obj, s.c_str());
  int w = fitText(l.obj, l.look, s.c_str(), l.room);
  if (l.align == Text::Left) return;
  lv_obj_set_x(l.obj, l.align == Text::Right ? l.x - w : l.x - w / 2);
}

lv_obj_t *outline(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t c, int width = 1)
{
  lv_obj_t *o = box(parent, x, y, w, h, c, LV_OPA_TRANSP);
  lv_obj_set_style_border_color(o, c, 0);
  lv_obj_set_style_border_width(o, width, 0);
  return o;
}

lv_obj_t *disc(lv_obj_t *parent, int cx, int cy, int r, lv_color_t c)
{
  lv_obj_t *o = box(parent, cx - r, cy - r, 2 * r + 1, 2 * r + 1, c);
  lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
  return o;
}

// ---- spirit level ---------------------------------------------------------------------------------------------------

constexpr int LV_TX = 24, LV_TY = 44, LV_TW = 380, LV_TH = 52, LV_TC = LV_TX + LV_TW / 2;
constexpr int LV_RX = 528, LV_RY = 90, LV_RR = 60;

struct LevelParts {
  lv_obj_t *bubble = nullptr, *halo = nullptr, *dot = nullptr, *dot_halo = nullptr;
  Text title, note, ax, ay, axes;
};

// ---- coin -----------------------------------------------------------------------------------------------------------

constexpr int CN_X = 118, CN_Y = 94, CN_R = 54, CN_X0 = 226;

struct CoinParts {
  lv_obj_t *halo = nullptr, *rim = nullptr, *face = nullptr;
  Text letter, word, hint, heads, tails;
};

// ---- breathing ------------------------------------------------------------------------------------------------------

constexpr int BR_X = 94, BR_Y = 86, BR_BIG = 132, BR_X0 = 190;

struct BreatheParts {
  lv_obj_t *halo = nullptr, *square = nullptr;
  Text head, sub, seconds, paused, cycles, beep;
};

// ---- scoreboard -----------------------------------------------------------------------------------------------------

constexpr int SC_KX = SCORE_KEY_X, SC_KY = SCORE_KEY_Y, SC_KW = SCORE_KEY_W, SC_KH = SCORE_KEY_H;

struct ScoreParts {
  lv_obj_t *digits[2] = {}, *key = nullptr;
  Text key_label;
};

// ---- lamp -----------------------------------------------------------------------------------------------------------

struct LampParts {
  lv_obj_t *plate = nullptr;
  Text name;
};

}  // namespace

struct ToolScreen {
  Kind kind = Kind::Level;
  lv_obj_t *root = nullptr;
  LevelParts level;
  CoinParts coin;
  BreatheParts breathe;
  ScoreParts score;
  LampParts lamp;
};

ToolScreen *toolCreate(lv_obj_t *parent, Kind kind)
{
  const theme::ThemeDef &t = theme::current();
  auto *s = new ToolScreen;
  s->kind = kind;
  s->root = screenRoot(parent);
  lv_obj_t *r = s->root;
  lv_color_t ghost = C(t.pal.ghost), dim = C(t.pal.ink_dim), halo = C(t.pal.halo), ink = C(t.pal.ink);
  switch (kind) {
    case Kind::Level: {
      LevelParts &p = s->level;
      outline(r, LV_TX, LV_TY, LV_TW, LV_TH, dim);
      outline(r, LV_TX + 1, LV_TY + 1, LV_TW - 2, LV_TH - 2, ghost);
      box(r, LV_TC - 30, LV_TY, 1, LV_TH, dim);
      box(r, LV_TC + 30, LV_TY, 1, LV_TH, dim);
      box(r, LV_TC, LV_TY, 1, 8, dim);
      box(r, LV_TC, LV_TY + LV_TH - 8, 1, 8, dim);
      if (t.glow) p.halo = disc(r, LV_TC, LV_TY + LV_TH / 2, 21, halo);
      p.bubble = disc(r, LV_TC, LV_TY + LV_TH / 2, 18, ink);
      lv_obj_t *round = disc(r, LV_RX, LV_RY, LV_RR, C(t.pal.surface));
      lv_obj_set_style_border_color(round, dim, 0);
      lv_obj_set_style_border_width(round, 2, 0);
      box(r, LV_RX - LV_RR + 4, LV_RY, 2 * LV_RR - 8, 1, ghost);
      box(r, LV_RX, LV_RY - LV_RR + 4, 1, 2 * LV_RR - 8, ghost);
      lv_obj_t *eye = disc(r, LV_RX, LV_RY, 20, C(t.pal.surface));
      lv_obj_set_style_border_color(eye, ghost, 0);
      lv_obj_set_style_border_width(eye, 2, 0);
      if (t.glow) p.dot_halo = disc(r, LV_RX, LV_RY, 14, halo);
      p.dot = disc(r, LV_RX, LV_RY, 12, ink);
      p.title = label(r, t, Ink::Dim, 2, LV_TX, 14);
      p.note = label(r, t, Ink::Accent, 2, LV_TX + LV_TW, 14, Text::Right);
      p.ax = label(r, t, Ink::Ink, 4, LV_TX, 114);
      p.ay = label(r, t, Ink::Dim, 3, LV_TX + 226, 124);
      p.axes = label(r, t, Ink::Dim, 2, LV_TX + 226, 102);
      break;
    }
    case Kind::Coin: {
      CoinParts &p = s->coin;
      if (t.glow) p.halo = ellipse(r, halo);
      p.rim = ellipse(r, dim);
      p.face = ellipse(r, ink);
      p.letter = label(r, t, Ink::Ink, 5, CN_X, CN_Y - 17, Text::Center);
      p.word = label(r, t, Ink::Ink, 4, CN_X0, 34);
      p.hint = label(r, t, Ink::Dim, 3, CN_X0, 84);
      p.heads = label(r, t, Ink::Ink, 3, CN_X0, 118);
      p.tails = label(r, t, Ink::Accent, 3, CN_X0 + 190, 118);
      break;
    }
    case Kind::Breathe: {
      BreatheParts &p = s->breathe;
      outline(r, BR_X - BR_BIG / 2 - 2, BR_Y - BR_BIG / 2 - 2, BR_BIG + 4, BR_BIG + 4, ghost);
      if (t.glow) p.halo = box(r, BR_X, BR_Y, 1, 1, halo);
      p.square = box(r, BR_X, BR_Y, 1, 1, ink);
      p.head = label(r, t, Ink::Ink, 5, BR_X0, 24);
      p.sub = label(r, t, Ink::Dim, 2, BR_X0, 90);
      p.seconds = label(r, t, Ink::Ink, 8, BR_X0, 84);
      p.paused = label(r, t, Ink::Dim, 2, BR_X0 + 70, 100);
      p.cycles = label(r, t, Ink::Dim, 3, 360, 100);
      p.beep = label(r, t, Ink::Dim, 2, 440, 140);
      break;
    }
    case Kind::Score: {
      ScoreParts &p = s->score;
      box(r, W / 2 - 1, 46, 2, 112, ghost);
      fx::DigitsLook dl = { readingGeom(t.digits.face), &readingDigits(t), true, true };
      for (int h = 0; h < 2; h++) {
        p.digits[h] = fx::digits(r, dl);
        int cx = h ? W * 3 / 4 : W / 4;
        lv_obj_set_pos(p.digits[h], cx - 150, 50);
        lv_obj_set_size(p.digits[h], 300, 100);
      }
      p.key = outline(r, SC_KX, SC_KY, SC_KW, SC_KH, dim);
      p.key_label = label(r, t, Ink::Dim, 2, SC_KX + SC_KW / 2, SC_KY + 7, Text::Center);
      break;
    }
    case Kind::Lamp: {
      LampParts &p = s->lamp;
      lv_obj_remove_style(r, &theme::styles().surface, 0);
      lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
      p.plate = box(r, 0, 126, 1, 34, lv_color_black());
      p.name = label(r, t, Ink::Ink, 3, W / 2, 132, Text::Center);
      break;
    }
  }
  if (t.border_w && kind != Kind::Lamp) {  // the lamp is one color all over
    lv_obj_t *f = box(r, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
    lv_obj_add_style(f, &theme::styles().frame, 0);
  }
  return s;
}

Kind toolKind(const ToolScreen *s) { return s->kind; }

static void levelUpdate(ToolScreen *s, const theme::ThemeDef &t, const model::ToolView::Level &v)
{
  LevelParts &p = s->level;
  lv_color_t c = C(v.level ? t.pal.accent : t.pal.ink);
  int bx = std::clamp(LV_TC - (int)(v.ax * 15.0f), LV_TX + 22, LV_TX + LV_TW - 23);
  setPos(p.bubble, bx - 18, LV_TY + LV_TH / 2 - 18);
  bgColor(p.bubble, c);
  if (p.halo) setPos(p.halo, bx - 21, LV_TY + LV_TH / 2 - 21);
  float ox = -v.ax * 5.0f, oy = -v.ay * 5.0f, len = sqrtf(ox * ox + oy * oy);
  if (len > LV_RR - 16) ox *= (LV_RR - 16) / len, oy *= (LV_RR - 16) / len;
  setPos(p.dot, LV_RX + (int)ox - 12, LV_RY + (int)oy - 12);
  bgColor(p.dot, c);
  if (p.dot_halo) setPos(p.dot_halo, LV_RX + (int)ox - 14, LV_RY + (int)oy - 14);
  setText(p.title, t, v.title, Ink::Dim);
  setText(p.note, t, v.note, Ink::Accent);
  char buf[24];
  snprintf(buf, sizeof(buf), "%+.1f°", v.ax);
  setText(p.ax, t, buf, Ink::Ink);
  snprintf(buf, sizeof(buf), "%+.1f°", v.ay);
  setText(p.ay, t, buf, Ink::Dim);
  setText(p.axes, t, v.axes, Ink::Dim);
}

static void coinUpdate(ToolScreen *s, const theme::ThemeDef &t, const model::ToolView::Coin &v)
{
  CoinParts &p = s->coin;
  int ry = std::max(3, (int)(CN_R * fabsf(v.c)));
  int cy = CN_Y - (int)v.hop;
  if (p.halo) ellipseAt(p.halo, CN_X, cy, CN_R + 3, ry + 3);
  ellipseAt(p.rim, CN_X, cy + 4, CN_R, ry);
  ellipseAt(p.face, CN_X, cy, CN_R, ry);
  bgColor(p.face, C(v.face ? t.pal.accent : t.pal.ink));
  setText(p.letter, t, ry > 38 ? v.letter : std::string(), Ink::Ink);
  if (ry > 38) {
    fx::dotLabelInk(p.letter.obj, C(t.pal.surface), false, C(t.pal.surface));
    setPos(p.letter.obj, lv_obj_get_style_x(p.letter.obj, LV_PART_MAIN), cy - 17 - 2 * p.letter.look.p);
  }
  // the big line: "..." in the air, the prompt before the first flip, else the result
  if (v.flipping) setText(p.word, t, "...", Ink::Dim);
  else setText(p.word, t, v.word, v.last == 1 ? Ink::Accent : Ink::Ink);
  setText(p.hint, t, v.flipping ? std::string() : v.hint, Ink::Dim);
  setText(p.heads, t, v.heads, Ink::Ink);
  setText(p.tails, t, v.tails, Ink::Accent);
}

static void breatheUpdate(ToolScreen *s, const theme::ThemeDef &t, const model::ToolView::Breathe &v)
{
  BreatheParts &p = s->breathe;
  int sz = v.size;
  setPos(p.square, BR_X - sz / 2, BR_Y - sz / 2);
  setSize(p.square, sz, sz);
  bgColor(p.square, C(v.phase % 2 ? t.pal.accent : t.pal.ink));
  if (p.halo) {
    setPos(p.halo, BR_X - sz / 2 - 2, BR_Y - sz / 2 - 2);
    setSize(p.halo, sz + 4, sz + 4);
  }
  // fresh: the prompt (smaller) and the method; running: the phase, its seconds and the cycles
  if (v.fresh != (p.head.look.p == 3)) {
    lv_obj_delete(p.head.obj);
    p.head = label(s->root, t, Ink::Ink, v.fresh ? 3 : 5, BR_X0, v.fresh ? 52 : 24);
  }
  setText(p.head, t, v.head, v.fresh ? Ink::Ink : v.phase % 2 ? Ink::Accent : Ink::Ink);
  setText(p.sub, t, v.fresh ? v.sub : std::string(), Ink::Dim);
  setText(p.seconds, t, v.fresh ? std::string() : v.seconds, v.running ? Ink::Ink : Ink::Dim);
  setText(p.paused, t, v.fresh ? std::string() : v.paused, Ink::Dim);
  setText(p.cycles, t, v.fresh ? std::string() : v.cycles, Ink::Dim);
  setText(p.beep, t, v.beep_line, v.beep ? Ink::Dim : Ink::Ghost);
}

static void scoreUpdate(ToolScreen *s, const theme::ThemeDef &t, const model::ToolView::Score &v)
{
  ScoreParts &p = s->score;
  char d[4];
  snprintf(d, sizeof(d), "%d", std::clamp(v.left, 0, 99));
  fx::digitsSet(p.digits[0], d, false);
  snprintf(d, sizeof(d), "%d", std::clamp(v.right, 0, 99));
  fx::digitsSet(p.digits[1], d, true);
  lv_color_t edge = C(v.armed ? t.pal.accent : t.pal.ink_dim);
  if (!lv_color_eq(lv_obj_get_style_border_color(p.key, LV_PART_MAIN), edge)) lv_obj_set_style_border_color(p.key, edge, 0);
  setText(p.key_label, t, v.key, v.armed ? Ink::Accent : Ink::Dim);
}

static void lampUpdate(ToolScreen *s, const theme::ThemeDef &t, const model::ToolView::Lamp &v)
{
  LampParts &p = s->lamp;
  lv_color_t c = lv_color_hex(v.rgb);
  bgColor(s->root, c);
  bgColor(p.plate, c);
  show(p.plate, v.name_shown);
  setText(p.name, t, v.name_shown ? v.name : std::string(), Ink::Ink);
  if (!v.name_shown) return;
  lv_color_t ink = v.dark_ink ? lv_color_black() : lv_color_white();
  fx::dotLabelInk(p.name.obj, ink, false, ink);
  int w = fx::dotTextWidth(p.name.look, v.name.c_str());
  setPos(p.plate, (W - w) / 2 - 10, 126);
  setSize(p.plate, w + 20, 34);
}

void toolUpdate(ToolScreen *s, const model::ToolView &v)
{
  if (!s || v.kind != s->kind) return;
  const theme::ThemeDef &t = theme::current();
  switch (v.kind) {
    case Kind::Level: levelUpdate(s, t, v.level); break;
    case Kind::Coin: coinUpdate(s, t, v.coin); break;
    case Kind::Breathe: breatheUpdate(s, t, v.breathe); break;
    case Kind::Score: scoreUpdate(s, t, v.score); break;
    case Kind::Lamp: lampUpdate(s, t, v.lamp); break;
  }
}

void toolDelete(ToolScreen *s)
{
  if (!s) return;
  lv_obj_delete(s->root);
  delete s;
}

}  // namespace ui::screens
