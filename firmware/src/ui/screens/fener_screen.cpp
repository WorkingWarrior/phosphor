#include "fener_screen.h"

#include <cstddef>
#include <cstring>

#include "../fx/dot_label.h"
#include "fener_art.h"
#include "kit.h"

namespace ui::screens {

namespace fa = fener_art;

// The generated art as the screen takes it: the segment table has the same layout, the ghost flags are made here.
static_assert(sizeof(fa::Seg) == sizeof(LcdSeg) && offsetof(fa::Seg, off) == offsetof(LcdSeg, off) &&
                  offsetof(fa::Seg, w) == offsetof(LcdSeg, w),
              "fener_art::Seg and LcdSeg agree");
namespace {
struct Ghosts {
  bool v[model::fener_seg::SEG_COUNT];
  constexpr Ghosts() : v()
  {
    for (int i = 0; i < model::fener_seg::SEG_COUNT; i++) v[i] = model::fener_seg::ghosted((uint8_t)i);
  }
};
constexpr Ghosts GHOSTS;
}  // namespace

FenerArt fenerLcdArt()
{
  FenerArt a;
  a.backdrop_rle = fa::BACKDROP_RLE;
  a.backdrop_len = fa::BACKDROP_RLE_LEN;
  a.segs = reinterpret_cast<const LcdSeg *>(fa::SEGS);
  a.bits = fa::BITS;
  a.ghosted = GHOSTS.v;
  a.count = model::fener_seg::SEG_COUNT;
  a.ink = fa::INK;
  a.ghost_pct = fa::GHOST_PCT;
  a.shadow_pct = fa::SHADOW_PCT;
  a.shadow_dx = fa::SHADOW_DX;
  a.shadow_dy = fa::SHADOW_DY;
  return a;
}

namespace {

constexpr theme::Rgb PAPER = 0xC6CBBA;  // the bare LCD under the title and pause cards: rgb(198, 203, 186)

lv_color_t from565(uint16_t c)
{
  return lv_color_make((uint8_t)(((c >> 11) & 31) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63),
                       (uint8_t)((c & 31) * 255 / 31));
}

lv_opa_t pct(int p) { return (lv_opa_t)((p * 255 + 50) / 100); }

// pct percent of b over a, per RGB565 channel (as the legacy renderer mixed the ghosts)
uint16_t mix565(uint16_t a, uint16_t b, int pct)
{
  int q = 100 - pct;
  int r = ((a >> 11) * q + (b >> 11) * pct) / 100;
  int g = (((a >> 5) & 63) * q + ((b >> 5) & 63) * pct) / 100;
  int bl = ((a & 31) * q + (b & 31) * pct) / 100;
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

bool bit(const uint8_t *bits, const LcdSeg &g, int x, int y)
{
  return bits[g.off + (size_t)y * ((g.w + 7) >> 3) + (x >> 3)] & (0x80 >> (x & 7));
}

}  // namespace

struct FenerScreen {
  lv_obj_t *root = nullptr, *title = nullptr, *pause = nullptr;
  uint16_t *backdrop = nullptr;  // the print, decoded
  uint8_t *masks = nullptr;      // every segment's mask as A8
  lv_image_dsc_t back_dsc = {};
  lv_image_dsc_t dsc[model::FenerView::MAX_SEGS] = {};
  lv_obj_t *shadow[model::FenerView::MAX_SEGS] = {}, *ink[model::FenerView::MAX_SEGS] = {};
  int8_t state[model::FenerView::MAX_SEGS];  // -1 unknown, 0 unlit, 1 lit
  int count = 0;
  fx::DotLook p2 = {}, p3 = {}, p4 = {};
  lv_obj_t *t_game[2] = {}, *t_seas[2] = {}, *t_click = nullptr, *click_card = nullptr;
  lv_obj_t *t_pause = nullptr, *t_resume = nullptr, *t_leave = nullptr;
  int cx[2] = {};
};

namespace {

// A printed card on the bare LCD: paper with a 2 px ink frame.
lv_obj_t *card(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t ink)
{
  lv_obj_t *o = box(parent, x, y, w, h, C(PAPER));
  lv_obj_set_style_border_color(o, ink, 0);
  lv_obj_set_style_border_width(o, 2, 0);
  return o;
}

void centered(lv_obj_t *l, const fx::DotLook &k, const std::string &s, int cx)
{
  if (strcmp(lv_label_get_text(fx::dotLabelMain(l)), s.c_str()) == 0) return;
  fx::dotLabelText(l, s.c_str());
  lv_obj_set_x(l, cx - fx::dotTextWidth(k, s.c_str()) / 2);
}

}  // namespace

FenerScreen *fenerCreate(lv_obj_t *parent, const FenerArt &a)
{
  auto *s = new FenerScreen;
  memset(s->state, -1, sizeof(s->state));
  s->root = screenRoot(parent);
  s->count = a.count < model::FenerView::MAX_SEGS ? a.count : model::FenerView::MAX_SEGS;

  // the print
  s->backdrop = (uint16_t *)lv_malloc((size_t)W * H * 2);
  if (s->backdrop) {
    uint32_t o = 0;
    for (uint32_t i = 0; i + 1 < a.backdrop_len && o < (uint32_t)(W * H); i += 2) {
      uint32_t run = a.backdrop_rle[i];
      uint16_t c = a.backdrop_rle[i + 1];
      while (run-- && o < (uint32_t)(W * H)) s->backdrop[o++] = c;
    }
    while (o < (uint32_t)(W * H)) s->backdrop[o++] = 0;
    // The unlit segments' faint ink never changes, so it is part of the picture: a lit segment's ink covers its ghost
    // completely, and only the lit ones are objects (with their shadows).
    for (int i = 0; i < s->count; i++) {
      if (!a.ghosted || !a.ghosted[i]) continue;
      const LcdSeg &g = a.segs[i];
      for (int y = 0; y < g.h; y++) {
        int sy = g.y + y;
        if (sy < 0 || sy >= H) continue;
        for (int x = 0; x < g.w; x++) {
          int sx = g.x + x;
          if (sx < 0 || sx >= W || !bit(a.bits, g, x, y)) continue;
          uint16_t &c = s->backdrop[sy * W + sx];
          c = mix565(c, a.ink, a.ghost_pct);
        }
      }
    }
    lv_image_dsc_t &d = s->back_dsc;
    d.header.magic = LV_IMAGE_HEADER_MAGIC;
    d.header.cf = LV_COLOR_FORMAT_RGB565;
    d.header.w = W;
    d.header.h = H;
    d.header.stride = W * 2;
    d.data_size = W * H * 2;
    d.data = (const uint8_t *)s->backdrop;
    lv_obj_t *img = lv_image_create(s->root);
    lv_obj_set_clickable(img, false);
    lv_image_set_src(img, &d);
  }

  // the segments: 1-bit masks to A8 (LVGL's software renderer draws A8, not A1)
  size_t area = 0;
  for (int i = 0; i < s->count; i++) area += (size_t)a.segs[i].w * a.segs[i].h;
  s->masks = area ? (uint8_t *)lv_malloc(area) : nullptr;
  if (s->masks) {
    uint8_t *m = s->masks;
    for (int i = 0; i < s->count; i++) {
      const LcdSeg &g = a.segs[i];
      for (int y = 0; y < g.h; y++) {
        for (int x = 0; x < g.w; x++) m[y * g.w + x] = bit(a.bits, g, x, y) ? 255 : 0;
      }
      lv_image_dsc_t &d = s->dsc[i];
      d.header.magic = LV_IMAGE_HEADER_MAGIC;
      d.header.cf = LV_COLOR_FORMAT_A8;
      d.header.w = g.w;
      d.header.h = g.h;
      d.header.stride = g.w;
      d.data_size = (uint32_t)g.w * g.h;
      d.data = m;
      m += (size_t)g.w * g.h;
    }
    // all shadows under all inks, as the LCD's layers: print (with the ghosts), shadows, inks
    lv_color_t ink = from565(a.ink);
    for (int pass = 0; pass < 2; pass++) {
      for (int i = 0; i < s->count; i++) {
        const LcdSeg &g = a.segs[i];
        lv_obj_t *o = lv_image_create(s->root);
        lv_obj_set_clickable(o, false);
        lv_image_set_src(o, &s->dsc[i]);
        lv_obj_set_style_image_recolor(o, pass ? ink : lv_color_black(), 0);
        lv_obj_set_style_image_recolor_opa(o, LV_OPA_COVER, 0);
        if (pass) {
          lv_obj_set_pos(o, g.x, g.y);
          s->ink[i] = o;
        } else {
          lv_obj_set_pos(o, g.x + a.shadow_dx, g.y + a.shadow_dy);
          lv_obj_set_style_image_opa(o, pct(a.shadow_pct), 0);
          s->shadow[i] = o;
        }
        lv_obj_set_hidden(o, true);
      }
    }
  }

  // the title cards (Game A left of the split, Game B right), the click switch, and the pause card
  lv_color_t ink = from565(a.ink);
  auto look = [&](int p) {
    fx::DotLook k = {};
    k.face = fx::Face::Vfd;
    k.p = k.d = (uint8_t)p;
    k.ink = ink;
    return k;
  };
  s->p2 = look(2);
  s->p3 = look(3);
  s->p4 = look(4);
  const int split = W / 2 + 56;
  s->cx[0] = (110 + split) / 2;
  s->cx[1] = (split + W) / 2;
  s->title = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
  for (int g = 0; g < 2; g++) {
    card(s->title, s->cx[g] - 96, 52, 192, 66, ink);
    s->t_game[g] = text(s->title, s->p3, 0, 60);
    s->t_seas[g] = text(s->title, s->p2, 0, 94);
  }
  s->click_card = card(s->title, 0, 3, 40, 22, ink);
  s->t_click = text(s->title, s->p2, 0, 7);
  s->pause = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
  card(s->pause, 150, 46, 340, 82, ink);
  s->t_pause = text(s->pause, s->p4, 0, 54);
  s->t_resume = text(s->pause, s->p2, 0, 90);
  s->t_leave = text(s->pause, s->p2, 0, 108);
  show(s->title, false);
  show(s->pause, false);
  return s;
}

void fenerUpdate(FenerScreen *s, const model::FenerView &v)
{
  int n = v.segs < s->count ? v.segs : s->count;
  if (s->masks) {
    for (int i = 0; i < n; i++) {
      int8_t st = v.lit[i] ? 1 : 0;
      if (st == s->state[i]) continue;
      s->state[i] = st;
      show(s->shadow[i], st);
      show(s->ink[i], st);
    }
  }
  show(s->title, v.card == model::FenerView::Card::Title);
  show(s->pause, v.card == model::FenerView::Card::Pause);
  if (v.card == model::FenerView::Card::Title) {
    for (int g = 0; g < 2; g++) {
      centered(s->t_game[g], s->p3, v.game[g], s->cx[g]);
      centered(s->t_seas[g], s->p2, v.seas[g], s->cx[g]);
    }
    if (strcmp(lv_label_get_text(fx::dotLabelMain(s->t_click)), v.click.c_str()) != 0) {
      fx::dotLabelText(s->t_click, v.click.c_str());
      int w = fx::dotTextWidth(s->p2, v.click.c_str()) + 12;
      lv_obj_set_pos(s->click_card, W - 8 - w, 3);
      lv_obj_set_width(s->click_card, w);
      lv_obj_set_x(s->t_click, W - 8 - w + 6);
    }
  } else if (v.card == model::FenerView::Card::Pause) {
    centered(s->t_pause, s->p4, v.pause, W / 2);
    centered(s->t_resume, s->p2, v.resume, W / 2);
    centered(s->t_leave, s->p2, v.leave, W / 2);
  }
}

void fenerDelete(FenerScreen *s)
{
  if (!s) return;
  lv_obj_delete(s->root);
  lv_free(s->backdrop);
  lv_free(s->masks);
  delete s;
}

}  // namespace ui::screens
