#include "blackjack_screen.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include "../fx/dot_label.h"
#include "../fx/sprite.h"
#include "kit.h"

namespace ui::screens {

using theme::Ink;
using theme::rgb;
using V = model::BlackjackView;

namespace {

constexpr int DLR_W = 150;                  // the dealer character
constexpr int CW = 60, CH = 70;             // a card
constexpr int ROW_D = 7, ROW_P = 94;        // dealer row, player row (y)
constexpr int HAND_X = 206, HAND_W = 300;   // the cards of a hand
constexpr int TOT_X = 154;                  // a hand's total, left of its cards
constexpr int SIDE_X = 514, SIDE_W = 118;   // score, pips and the buttons
constexpr int PIP_Y = 48, PIP = 9, PIP_PITCH = 11;
constexpr int BTN_Y0 = 64, BTN_H = 48, BTN_PITCH = 54;
constexpr int FELT_X = DLR_W + 2, FELT_Y = 2, FELT_W = SIDE_X - 6 - FELT_X, FELT_H = H - 4;
constexpr int BUBBLE_X = 144, BUBBLE_Y = 30, BUBBLE_TEXT_W = 250, BUBBLE_LINES = 4;

// Suits, 9 wide, each '#' a block.
const char *const SPADE[] = { "....#....", "...###...", "..#####..", ".#######.", "#########",
                              "#########", "#########", ".##.#.##.", "....#....", "...###..." };
const char *const HEART[] = { ".##...##.", "####.####", "#########", "#########", ".#######.", "..#####..", "...###...", "....#...." };
const char *const DIAMOND[] = { "....#....", "...###...", "..#####..", ".#######.", "#########",
                                ".#######.", "..#####..", "...###...", "....#...." };
const char *const CLUB[] = { "...###...", "..#####..", "..#####..", "...###...", ".###.###.",
                             "#########", "#########", ".##.#.##.", "....#....", "...###..." };
const int SUIT_ROWS[4] = { 10, 8, 9, 10 };
const char *const *const SUITS[4] = { SPADE, HEART, DIAMOND, CLUB };
const char *const RANKS[13] = { "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K", "A" };

// The table's colors per theme (the legacy game's own, beside the theme palette).
struct Pal {
  theme::Rgb face, edge, inkb, inkr, felt, felt2, back1, back2, wall;
};

Pal pal(const theme::ThemeDef &t)
{
  const theme::Palette &p = t.pal;
  switch (theme::currentId()) {
    case theme::Id::C64:
      return { 0xFFFFFF, rgb(149, 149, 149), 0x000000, rgb(136, 57, 57), rgb(88, 141, 67), rgb(68, 117, 52), p.halo, p.surface, p.surface };
    case theme::Id::Amiga:
      return { 0xFFFFFF, rgb(0, 0, 34), rgb(0, 0, 34), rgb(221, 68, 0), rgb(0, 102, 68), rgb(0, 85, 68), rgb(0, 68, 136), rgb(255, 136, 0), rgb(0, 85, 170) };
    case theme::Id::Atari:
      return { rgb(236, 236, 236), rgb(160, 160, 200), rgb(24, 26, 80), rgb(200, 72, 48), rgb(28, 88, 44), rgb(36, 104, 52), rgb(24, 26, 80), rgb(160, 160, 200), 0x000000 };
    default:
      return { p.ghost, p.ink_dim, p.ink, p.accent, rgb(2, 14, 14), rgb(4, 24, 24), p.ghost, p.ink_dim, p.surface };
  }
}

// Tiles for LVGL's tiled background images (A8: drawn in the object's image recolor).
const uint8_t DOT10[100] = { 255 };  // one dot in a 10 px cell
const uint8_t DOT8[64] = { 255 };    // one dot in an 8 px cell
uint8_t CHECK12[144];                // a card back's checks: two 6 px squares in a 12 px cell

lv_image_dsc_t a8(const uint8_t *data, int w, int h)
{
  lv_image_dsc_t d = {};
  d.header.magic = LV_IMAGE_HEADER_MAGIC;
  d.header.cf = LV_COLOR_FORMAT_A8;
  d.header.w = w;
  d.header.h = h;
  d.header.stride = w;
  d.data_size = w * h;
  d.data = data;
  return d;
}

lv_image_dsc_t DOT10_DSC = a8(DOT10, 10, 10), DOT8_DSC = a8(DOT8, 8, 8), CHECK12_DSC = a8(CHECK12, 12, 12);

lv_obj_t *tiled(lv_obj_t *parent, int x, int y, int w, int h, const lv_image_dsc_t *tile, lv_color_t c)
{
  lv_obj_t *o = box(parent, x, y, w, h, c, LV_OPA_TRANSP);
  lv_obj_set_style_bg_image_src(o, tile, 0);
  lv_obj_set_style_bg_image_tiled(o, true, 0);
  lv_obj_set_style_bg_image_recolor(o, c, 0);
  lv_obj_set_style_bg_image_recolor_opa(o, LV_OPA_COVER, 0);
  return o;
}

// Edges of a raised (Amiga) block: lit top and left, shaded bottom and right, 2 px.
void raise(lv_obj_t *o, int w, int h, lv_color_t hi, lv_color_t lo)
{
  lv_obj_set_style_border_color(o, hi, 0);
  lv_obj_set_style_border_width(o, 2, 0);
  lv_obj_set_style_border_side(o, (lv_border_side_t)(LV_BORDER_SIDE_TOP | LV_BORDER_SIDE_LEFT), 0);
  lv_obj_t *q = box(o, -2, -2, w, h, lo, LV_OPA_TRANSP);  // children sit inside the border
  lv_obj_set_style_border_color(q, lo, 0);
  lv_obj_set_style_border_width(q, 2, 0);
  lv_obj_set_style_border_side(q, (lv_border_side_t)(LV_BORDER_SIDE_BOTTOM | LV_BORDER_SIDE_RIGHT), 0);
}

// The speech bubble's tail: ten rows going down and left toward the dealer's head, 32 px wide from bubble x + 4.
char TAIL_FILL[10][33], TAIL_EDGE[10][33];
const char *TAIL_FILL_ROWS[10], *TAIL_EDGE_ROWS[10];

void tables()
{
  static bool done = false;
  if (done) return;
  done = true;
  for (int y = 0; y < 12; y++)
    for (int x = 0; x < 12; x++) CHECK12[y * 12 + x] = ((x / 6) + (y / 6)) & 1 ? 255 : 0;
  for (int i = 0; i < 10; i++) {
    int x0 = 18 - 2 * i, w = 14 - i;
    for (int x = 0; x < 32; x++) {
      bool in = x >= x0 && x < x0 + w, edge = in && (x < x0 + 2 || x >= x0 + w - 2);
      TAIL_FILL[i][x] = in && !edge ? '#' : '.';
      TAIL_EDGE[i][x] = edge ? '#' : '.';
    }
    TAIL_FILL[i][32] = TAIL_EDGE[i][32] = 0;
    TAIL_FILL_ROWS[i] = TAIL_FILL[i];
    TAIL_EDGE_ROWS[i] = TAIL_EDGE[i];
  }
}

struct Card {
  lv_obj_t *o = nullptr, *back = nullptr, *rank = nullptr, *small = nullptr, *big = nullptr;
  int rank_v = -1, suit = -1;
};

struct Button {
  lv_obj_t *o = nullptr, *deco = nullptr, *l3 = nullptr, *l2 = nullptr;
  fx::DotLook k3 = {}, k2 = {};
  int h = 0;
  std::string label;
  int on = -1;
};

}  // namespace

struct BlackjackScreen {
  const theme::ThemeDef *t = nullptr;  // the theme it was built for
  theme::Id id = theme::Id::Vfd;
  Pal p = {};
  lv_obj_t *root = nullptr, *dealer = nullptr, *table = nullptr, *start = nullptr, *over = nullptr;
  lv_image_dsc_t dealer_dsc = {};
  uint8_t *dealer_px = nullptr;
  size_t dealer_cap = 0;
  int dealer_id = -2;
  Card dl[V::MAX_CARDS], pl[V::MAX_CARDS];
  Text dl_total, pl_total, result;
  Text score_p, score_d, score_dash, you, house;
  lv_obj_t *pips[V::HANDS] = {};
  int pip_state[V::HANDS];
  Button main, hit, stand;
  lv_obj_t *ring = nullptr;
  Text title, hands, match, big_p, big_d, big_dash;
  lv_obj_t *bubble = nullptr, *tail_fill = nullptr, *tail_edge = nullptr;
  lv_obj_t *lines[BUBBLE_LINES] = {};
  fx::DotLook bubble_look = {};
  std::string bubble_text;
};

BlackjackSpot blackjackSpot(int x, int y, bool one_button)
{
  if (x < DLR_W) return BlackjackSpot::Dealer;
  if (x < SIDE_X - 6 || y < BTN_Y0 - 2) return BlackjackSpot::None;
  if (one_button) return BlackjackSpot::Main;
  return y < BTN_Y0 + BTN_H + (BTN_PITCH - BTN_H) / 2 ? BlackjackSpot::Hit : BlackjackSpot::Stand;
}

namespace {

void wall(BlackjackScreen *s, const theme::ThemeDef &t)
{
  lv_obj_t *w = box(s->root, 0, 0, DLR_W, H, C(s->p.wall));
  switch (s->id) {
    case theme::Id::C64:
      for (int j = 0; j < H; j += 16) box(w, 0, j, DLR_W, 2, C(rgb(68, 56, 140)));
      break;
    case theme::Id::Amiga: {  // copper sky: bars from deep red through orange to blue
      static const theme::Rgb COPPER[] = { rgb(68, 0, 68),     rgb(119, 0, 68),    rgb(170, 34, 34),
                                           rgb(221, 85, 0),    rgb(255, 136, 0),   rgb(255, 187, 68),
                                           rgb(255, 221, 136), rgb(136, 187, 221), rgb(68, 136, 204) };
      int j0 = 0, k0 = 0;
      for (int j = 0; j <= H; j += 6) {
        int k = j < H ? std::min(8, j * 9 / H) : -1;
        if (k == k0) continue;
        box(w, 0, j0, DLR_W, std::min(j, H) - j0, C(COPPER[k0]));
        j0 = j;
        k0 = k;
      }
      break;
    }
    case theme::Id::Atari:
      for (int j = 0; j < H; j += 24) box(w, 0, j + 4, DLR_W, std::min(8, H - j - 4), C(rgb(24, 26, 80)));
      break;
    default:
      tiled(w, 6, 10, DLR_W - 6, H - 10, &DOT10_DSC, C(t.pal.ghost));
      box(w, DLR_W - 1, 0, 1, H, C(t.pal.ghost));
      break;
  }
}

void felt(BlackjackScreen *s, const theme::ThemeDef &t)
{
  const int x = FELT_X, y = FELT_Y, w = FELT_W, h = FELT_H;
  lv_obj_t *f = box(s->root, x, y, w, h, C(s->p.felt));
  switch (s->id) {
    case theme::Id::C64:
      lv_obj_set_style_border_color(f, C(t.pal.halo), 0);
      lv_obj_set_style_border_width(f, 2, 0);
      break;
    case theme::Id::Amiga: {  // a little shading: the light falls from the top
      const theme::Rgb band[5] = { rgb(0, 119, 85), rgb(0, 110, 77), s->p.felt, rgb(0, 94, 68), s->p.felt2 };
      int j0 = 0, k0 = 0;
      for (int j = 0; j <= h; j += 4) {
        int k = j < h ? j * 5 / h : -1;
        if (k == k0) continue;
        box(f, 0, j0, w, std::min(j, h) - j0, C(band[k0]));
        j0 = j;
        k0 = k;
      }
      lv_obj_t *e = box(s->root, x, y, w, h, lv_color_black(), LV_OPA_TRANSP);
      raise(e, w, h, lv_color_white(), C(rgb(0, 0, 34)));
      break;
    }
    case theme::Id::Atari:
      for (int j = 4; j < h; j += 8) box(f, 0, j, w, std::min(4, h - j), C(s->p.felt2));
      box(f, 0, 0, w, 4, C(rgb(236, 236, 236)));
      box(f, 0, h - 4, w, 4, C(rgb(236, 236, 236)));
      break;
    default: {
      lv_obj_set_style_border_color(f, C(t.pal.ink_dim), 0);
      lv_obj_set_style_border_width(f, 1, 0);
      lv_obj_t *in = outline(f, 1, 1, w - 4, h - 4, C(t.pal.ghost));
      (void)in;
      tiled(f, 7, 7, w - 14, h - 14, &DOT8_DSC, C(t.pal.ghost));  // the glass grid: faint dots
      break;
    }
  }
}

void cardCreate(BlackjackScreen *s, Card &c, const theme::ThemeDef &t)
{
  bool vfd = s->id == theme::Id::Vfd;
  c.o = box(s->table, 0, 0, CW, CH, C(s->p.face));
  lv_obj_set_style_border_color(c.o, C(s->p.edge), 0);
  lv_obj_set_style_border_width(c.o, 1, 0);
  if (vfd) {
    lv_obj_set_style_outline_color(c.o, C(t.pal.halo), 0);
    lv_obj_set_style_outline_width(c.o, 1, 0);
  }
  fx::DotLook k = theme::textLook(t, Ink::Ink, 3);
  c.rank = fx::dotLabel(c.o, k, "");
  lv_obj_set_pos(c.rank, 5 - 1, 4 - 1 - 2 * 3);  // inside the 1 px border
  c.small = fx::sprite(c.o, SPADE, 10, 2, lv_color_black());
  lv_obj_set_pos(c.small, 6 - 1, 27 - 1);
  c.big = fx::sprite(c.o, SPADE, 10, 3, lv_color_black());
  lv_obj_set_pos(c.big, CW - 31 - 1, CH - 34 - 1);
  c.back = box(c.o, -1, -1, CW, CH, C(s->p.back1));
  lv_obj_set_style_border_color(c.back, C(s->p.edge), 0);
  lv_obj_set_style_border_width(c.back, 1, 0);
  tiled(c.back, 3, 3, (CW - 8) / 6 * 6, (CH - 8) / 6 * 6, &CHECK12_DSC, C(s->p.back2));
  show(c.o, false);
}

void cardSet(BlackjackScreen *s, Card &c, const V::Card &v, int tx, int ty, const theme::ThemeDef &t)
{
  if (!c.o) cardCreate(s, c, t);
  show(c.o, v.shown);
  if (!v.shown) return;
  float e = 1 - (1 - v.slide) * (1 - v.slide);
  setPos(c.o, tx + (int)((540 - tx) * (1 - e)), ty + (int)((-80 - ty) * (1 - e)));
  show(c.back, v.down);
  if (v.down || (c.rank_v == v.rank && c.suit == v.suit)) return;
  c.rank_v = v.rank;
  c.suit = v.suit;
  bool red = v.suit == 1 || v.suit == 2;
  lv_color_t ink = C(red ? s->p.inkr : s->p.inkb);
  if (s->id == theme::Id::Vfd) {  // the glowing inks
    fx::DotLook k = theme::textLook(t, red ? Ink::Accent : Ink::Ink, 3);
    fx::dotLabelInk(c.rank, k.ink, k.glow, k.glow_c);
  } else {
    fx::dotLabelInk(c.rank, ink, false, lv_color_black());
  }
  fx::dotLabelText(c.rank, RANKS[v.rank % 13]);
  int su = v.suit & 3;
  fx::spriteRows(c.small, SUITS[su], SUIT_ROWS[su]);
  fx::spriteRows(c.big, SUITS[su], SUIT_ROWS[su]);
  fx::spriteColor(c.small, ink);
  fx::spriteColor(c.big, ink);
}

void hand(BlackjackScreen *s, Card *cards, const V::Card *v, int n, int y, const theme::ThemeDef &t)
{
  int step = n > 1 ? std::min(CW + 6, (HAND_W - CW) / (n - 1)) : 0;
  for (int i = 0; i < V::MAX_CARDS; i++) {
    if (i < n) cardSet(s, cards[i], v[i], HAND_X + i * step, y, t);
    else if (cards[i].o) show(cards[i].o, false);
  }
}

// A button's look per theme: the frame, the fill, the ink, on (takes a press) or off.
void buttonCreate(BlackjackScreen *s, Button &b, int y, int h, const theme::ThemeDef &t)
{
  b.h = h;
  b.o = box(s->root, SIDE_X, y, SIDE_W, h, lv_color_black(), LV_OPA_COVER);
  switch (s->id) {
    case theme::Id::C64:
      lv_obj_set_style_border_color(b.o, C(t.pal.halo), 0);
      lv_obj_set_style_border_width(b.o, 1, 0);
      break;
    case theme::Id::Amiga: raise(b.o, SIDE_W, h, lv_color_white(), C(rgb(0, 0, 34))); break;
    case theme::Id::Atari: b.deco = box(b.o, 0, h - 4, SIDE_W, 4, lv_color_black()); break;
    default:
      lv_obj_set_style_border_width(b.o, 1, 0);
      lv_obj_set_style_outline_color(b.o, C(t.pal.halo), 0);
      lv_obj_set_style_outline_width(b.o, 1, 0);
      b.deco = outline(b.o, 1, 1, SIDE_W - 4, h - 4, C(t.pal.halo));
      break;
  }
  b.k3 = theme::textLook(t, Ink::Ink, 3);
  b.k2 = theme::textLook(t, Ink::Ink, 2);
  b.l3 = fx::dotLabel(b.o, b.k3, "");
  b.l2 = fx::dotLabel(b.o, b.k2, "");
}

void buttonSet(BlackjackScreen *s, Button &b, const std::string &label, bool on, const theme::ThemeDef &t)
{
  if (label == b.label && (int)on == b.on) return;
  bool relabel = label != b.label;
  b.label = label;
  b.on = on;
  lv_color_t ink;
  bool glow = false;
  switch (s->id) {
    case theme::Id::C64:
      bgColor(b.o, C(on ? t.pal.halo : t.pal.surface));
      ink = on ? lv_color_white() : C(t.pal.halo);
      break;
    case theme::Id::Amiga:
      bgColor(b.o, C(on ? rgb(153, 153, 170) : rgb(0, 68, 136)));
      ink = C(on ? rgb(0, 0, 34) : rgb(100, 140, 190));
      break;
    case theme::Id::Atari:
      bgColor(b.o, C(on ? rgb(252, 188, 116) : rgb(24, 26, 80)));
      bgColor(b.deco, C(on ? rgb(208, 128, 92) : rgb(0, 0, 0)));
      ink = on ? lv_color_black() : C(rgb(160, 160, 200));
      break;
    default:
      lv_obj_set_style_bg_opa(b.o, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
      bgColor(b.o, C(t.pal.ghost));
      lv_obj_set_style_border_color(b.o, C(on ? t.pal.ink : t.pal.ink_dim), 0);
      lv_obj_set_style_outline_opa(b.o, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
      show(b.deco, on);
      ink = C(on ? t.pal.ink : t.pal.ink_dim);
      glow = on;
      break;
  }
  fx::dotLabelInk(b.l3, ink, glow, C(t.pal.halo));
  fx::dotLabelInk(b.l2, ink, glow, C(t.pal.halo));
  if (!relabel) return;
  // the size that fits, centered (inside the border's box)
  int inner = lv_obj_get_style_border_width(b.o, LV_PART_MAIN);
  bool big = fx::dotTextWidth(b.k3, label.c_str()) <= SIDE_W - 6;
  lv_obj_t *l = big ? b.l3 : b.l2;
  const fx::DotLook &k = big ? b.k3 : b.k2;
  show(b.l3, big);
  show(b.l2, !big);
  fx::dotLabelText(l, label.c_str());
  int w = fitText(l, k, label.c_str(), SIDE_W - 6), th = 7 * k.p;
  int dy = s->id == theme::Id::Atari ? -2 : 0;
  lv_obj_set_pos(l, (SIDE_W - w) / 2 - inner, (b.h - th) / 2 + dy - 2 * k.p - inner);
}

void pipSet(BlackjackScreen *s, int i, V::Pip p, const theme::ThemeDef &t)
{
  if (s->pip_state[i] == (int)p) return;
  s->pip_state[i] = (int)p;
  lv_obj_t *o = s->pips[i];
  bool filled = p == V::Pip::Won || p == V::Pip::Lost || p == V::Pip::Push;
  theme::Rgb c = p == V::Pip::Won || p == V::Pip::Live ? t.pal.ink : p == V::Pip::Lost ? t.pal.accent : t.pal.ink_dim;
  lv_obj_set_style_bg_opa(o, filled ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_color(o, C(c), 0);
  lv_obj_set_style_border_width(o, filled ? 0 : 1, 0);
  lv_obj_set_style_border_color(o, C(c), 0);
  bool bar = p == V::Pip::Push;
  setPos(o, lv_obj_get_style_x(o, LV_PART_MAIN), bar ? PIP_Y + 3 : PIP_Y);
  setSize(o, PIP, bar ? 3 : PIP);
}

void bubbleCreate(BlackjackScreen *s, const theme::ThemeDef &t)
{
  bool vfd = s->id == theme::Id::Vfd;
  theme::Rgb fill = vfd ? t.pal.surface : 0xFFFFFF;
  theme::Rgb edge = vfd                         ? t.pal.ink
                    : s->id == theme::Id::C64   ? t.pal.halo
                    : s->id == theme::Id::Amiga ? rgb(0, 0, 34)
                                                : rgb(24, 26, 80);
  s->bubble = box(s->root, BUBBLE_X, BUBBLE_Y, 40, 30, C(fill));
  lv_obj_set_style_border_color(s->bubble, C(edge), 0);
  lv_obj_set_style_border_width(s->bubble, 2, 0);
  s->tail_fill = fx::sprite(s->root, TAIL_FILL_ROWS, 10, 1, C(fill));
  s->tail_edge = fx::sprite(s->root, TAIL_EDGE_ROWS, 10, 1, C(edge));
  s->bubble_look = theme::textLook(t, Ink::Ink, 2);
  if (!vfd) {
    s->bubble_look.ink = C(s->id == theme::Id::C64 ? rgb(53, 40, 121) : edge);
    s->bubble_look.glow = false;
    s->bubble_look.shadow = false;
  }
  for (int i = 0; i < BUBBLE_LINES; i++) {
    s->lines[i] = fx::dotLabel(s->bubble, s->bubble_look, "");
    lv_obj_set_pos(s->lines[i], 10 - 2, 6 - 2 + i * 18 - 2 * 2);
  }
  show(s->bubble, false);
  show(s->tail_fill, false);
  show(s->tail_edge, false);
}

// Words wrapped to lines of at most BUBBLE_TEXT_W px.
int wrap(const fx::DotLook &k, const std::string &text, std::string *lines)
{
  int n = 0;
  lines[0].clear();
  size_t p = 0;
  while (p < text.size() && n < BUBBLE_LINES) {
    size_t e = text.find(' ', p);
    std::string word = text.substr(p, e == std::string::npos ? std::string::npos : e - p);
    std::string trial = lines[n].empty() ? word : lines[n] + " " + word;
    if (!lines[n].empty() && fx::dotTextWidth(k, trial.c_str()) > BUBBLE_TEXT_W) {
      if (++n >= BUBBLE_LINES) break;
      lines[n] = word;
    } else {
      lines[n] = trial;
    }
    if (e == std::string::npos) break;
    p = e + 1;
  }
  return std::min(n + 1, BUBBLE_LINES);
}

void bubbleSet(BlackjackScreen *s, const std::string &text)
{
  bool on = !text.empty();
  show(s->bubble, on);
  show(s->tail_fill, on);
  show(s->tail_edge, on);
  if (!on || text == s->bubble_text) return;
  s->bubble_text = text;
  std::string lines[BUBBLE_LINES];
  int n = wrap(s->bubble_look, text, lines), tw = 0;
  for (int i = 0; i < BUBBLE_LINES; i++) {
    show(s->lines[i], i < n);
    if (i >= n) continue;
    fx::dotLabelText(s->lines[i], lines[i].c_str());
    tw = std::max(tw, fx::dotTextWidth(s->bubble_look, lines[i].c_str()));
  }
  int bw = tw + 20, bh = n * 18 + 12;
  setSize(s->bubble, bw, bh);
  setPos(s->tail_fill, BUBBLE_X + 4, BUBBLE_Y + bh - 2);
  setPos(s->tail_edge, BUBBLE_X + 4, BUBBLE_Y + bh - 2);
}

// The dealer's pose, expanded from palette indices into an RGB565 + alpha picture.
void dealerSet(BlackjackScreen *s, const BlackjackArt &a)
{
  if (a.id == s->dealer_id) return;
  s->dealer_id = a.id;
  if (!a.pal || !a.idx || !a.w || !a.h) {
    show(s->dealer, false);
    return;
  }
  int sx = a.sx ? a.sx : 1, sy = a.sy ? a.sy : 1;
  int w = a.w * sx, h = a.h * sy;
  if (w > DLR_W + 40 || h > H) {  // not the size this page is laid out for
    show(s->dealer, false);
    return;
  }
  size_t need = (size_t)w * h * 3;
  if (need > s->dealer_cap) {
    lv_free(s->dealer_px);
    s->dealer_px = (uint8_t *)lv_malloc(need);
    s->dealer_cap = s->dealer_px ? need : 0;
  }
  if (!s->dealer_px) {
    show(s->dealer, false);
    return;
  }
  uint16_t *rgb = (uint16_t *)s->dealer_px;
  uint8_t *alpha = s->dealer_px + (size_t)w * h * 2;
  for (int y = 0; y < h; y++) {
    const uint8_t *row = a.idx + (size_t)(y / sy) * a.w;
    for (int x = 0; x < w; x++) {
      uint8_t v = row[x / sx];
      rgb[y * w + x] = a.pal[v];
      alpha[y * w + x] = a.keyed && v == 0 ? 0 : 255;
    }
  }
  lv_image_dsc_t &d = s->dealer_dsc;
  d.header.magic = LV_IMAGE_HEADER_MAGIC;
  d.header.cf = LV_COLOR_FORMAT_RGB565A8;
  d.header.w = w;
  d.header.h = h;
  d.header.stride = w * 2;
  d.data_size = need;
  d.data = s->dealer_px;
  lv_image_set_src(s->dealer, &d);
  lv_obj_set_pos(s->dealer, 0, H - h);
  show(s->dealer, true);
  lv_obj_invalidate(s->dealer);
}

}  // namespace

BlackjackScreen *blackjackCreate(lv_obj_t *parent, const theme::ThemeDef &t)
{
  tables();
  auto *s = new BlackjackScreen;
  s->t = &t;
  s->id = theme::currentId();
  s->p = pal(t);
  for (int &p : s->pip_state) p = -1;
  s->root = screenRoot(parent);
  wall(s, t);
  s->dealer = lv_image_create(s->root);
  lv_obj_set_clickable(s->dealer, false);
  show(s->dealer, false);
  felt(s, t);

  // the hands (cards made as they are dealt), their totals and the result
  s->table = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
  s->dl_total = label(s->table, t, Ink::Ink, 2, TOT_X, ROW_D + 26);
  s->pl_total = label(s->table, t, Ink::Ink, 2, TOT_X, ROW_P + 26);
  s->dl_total.room = s->pl_total.room = 50;
  s->result = label(s->table, t, Ink::Ink, 2, HAND_X + HAND_W / 2, ROW_D + CH + 2, Text::Center);
  s->result.room = HAND_W;
  // the start screen: the name and the length of the match (low: the dealer's bubble covers the middle)
  s->start = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
  s->title = label(s->start, t, Ink::Accent, 7, 506 - 6, 12, Text::Right);
  s->hands = label(s->start, t, Ink::Ink, 3, 506 - 6, 132, Text::Right);
  // after the tenth hand: who took the match, and the score
  s->over = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
  s->match = label(s->over, t, Ink::Ink, 4, FELT_X + FELT_W / 2, 112, Text::Center);
  s->match.room = FELT_W - 8;  // the legacy page let a long translation run over the felt's edges
  int bx = FELT_X + FELT_W / 2 - 90;
  s->big_p = label(s->over, t, Ink::Ink, 9, bx, 30);
  s->big_d = label(s->over, t, Ink::Accent, 9, bx + 180, 30, Text::Right);
  s->big_dash = label(s->over, t, Ink::Dim, 9, bx + 90, 30, Text::Center);
  setText(s->big_dash, t, "-", Ink::Dim);

  // the side: score, pips, buttons
  s->score_p = label(s->root, t, Ink::Ink, 4, SIDE_X + 6, 6);
  s->score_d = label(s->root, t, Ink::Accent, 4, SIDE_X + SIDE_W - 6, 6, Text::Right);
  s->score_dash = label(s->root, t, Ink::Dim, 4, SIDE_X + SIDE_W / 2, 6, Text::Center);
  setText(s->score_dash, t, "-", Ink::Dim);
  s->you = label(s->root, t, Ink::Dim, 1, SIDE_X + 6, 37);
  s->house = label(s->root, t, Ink::Dim, 1, SIDE_X + SIDE_W - 6, 37, Text::Right);
  int px0 = SIDE_X + (SIDE_W - (V::HANDS - 1) * PIP_PITCH - PIP) / 2;
  for (int i = 0; i < V::HANDS; i++) s->pips[i] = box(s->root, px0 + i * PIP_PITCH, PIP_Y, PIP, PIP, C(t.pal.ink_dim));
  buttonCreate(s, s->main, BTN_Y0, H - 4 - BTN_Y0, t);
  buttonCreate(s, s->hit, BTN_Y0, BTN_H, t);
  buttonCreate(s, s->stand, BTN_Y0 + BTN_PITCH, BTN_H, t);
  lv_color_t rc = s->id == theme::Id::Vfd ? C(t.pal.accent) : lv_color_white();
  s->ring = outline(s->root, SIDE_X - 3, BTN_Y0 + BTN_PITCH - 3, SIDE_W + 6, BTN_H + 6, rc, 2);
  show(s->ring, false);

  bubbleCreate(s, t);
  if (t.border_w) {  // the machine's frame (the game covers the whole strip)
    lv_obj_t *f = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
    lv_obj_add_style(f, &theme::styles().frame, 0);
  }
  return s;
}

void blackjackUpdate(BlackjackScreen *s, const model::BlackjackView &v, const BlackjackArt &art)
{
  const theme::ThemeDef &t = *s->t;
  dealerSet(s, art);
  show(s->table, v.stage == V::Stage::Table);
  show(s->start, v.stage == V::Stage::Start);
  show(s->over, v.stage == V::Stage::Over);
  if (v.stage == V::Stage::Table) {
    hand(s, s->dl, v.dealer, v.n_dealer, ROW_D, t);
    hand(s, s->pl, v.player, v.n_player, ROW_P, t);
    setText(s->dl_total, t, v.dealer_total, v.dealer_total_hot ? Ink::Accent : Ink::Ink);
    setText(s->pl_total, t, v.player_total, v.player_total_hot ? Ink::Accent : Ink::Ink);
    setText(s->result, t, v.result, v.result_hot ? Ink::Accent : Ink::Ink);
  } else if (v.stage == V::Stage::Start) {
    setText(s->title, t, v.title, Ink::Accent);
    setText(s->hands, t, v.hands, Ink::Ink);
  } else {
    setText(s->match, t, v.match, v.match_hot ? Ink::Accent : Ink::Ink);
    setText(s->big_p, t, std::to_string(v.player_wins), Ink::Ink);
    setText(s->big_d, t, std::to_string(v.dealer_wins), Ink::Accent);
  }
  setText(s->score_p, t, std::to_string(v.player_wins), Ink::Ink);
  setText(s->score_d, t, std::to_string(v.dealer_wins), Ink::Accent);
  setText(s->you, t, v.you, Ink::Dim);
  setText(s->house, t, v.house, Ink::Dim);
  for (int i = 0; i < V::HANDS; i++) pipSet(s, i, v.pips[i], t);
  show(s->main.o, v.one_button);
  show(s->hit.o, !v.one_button);
  show(s->stand.o, !v.one_button);
  if (v.one_button) {
    buttonSet(s, s->main, v.main, v.buttons_on, t);
  } else {
    buttonSet(s, s->hit, v.hit, v.buttons_on, t);
    buttonSet(s, s->stand, v.stand, v.buttons_on, t);
  }
  show(s->ring, !v.one_button && v.stand_ring);
  bubbleSet(s, v.bubble);
}

void blackjackDelete(BlackjackScreen *s)
{
  if (!s) return;
  lv_obj_delete(s->root);
  lv_free(s->dealer_px);
  delete s;
}

}  // namespace ui::screens
