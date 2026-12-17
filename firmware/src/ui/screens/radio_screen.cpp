#include "radio_screen.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include "../fx/dot_label.h"
#include "../fx/dot_matrix.h"
#include "../fx/visualizer.h"
#include "kit.h"

namespace ui::screens {

using theme::Ink;
using theme::rgb;
using model::RadioView;

namespace {

constexpr int SLOT_X = 343, SLOT_Y = 28, SLOT_C = 26, SLOT_R = 32;  // the companion: 26 x 32 dots at 3 px
constexpr int VIS_X = 425, VIS_Y = 30;
constexpr int PRESET_X = 16, PRESET_PITCH = 87, PRESET_Y = 136, PRESET_W = 83, PRESET_H = 28;
constexpr int VOL_BARS = 20;

uint16_t rgb565(theme::Rgb v)
{
  return (uint16_t)((((v >> 16) & 0xff) >> 3) << 11 | (((v >> 8) & 0xff) >> 2) << 5 | ((v & 0xff) >> 3));
}

// The first n characters (UTF-8 code points) of s; pad: filled up to n with spaces (the VFD's unlit cells).
std::string fit(const std::string &s, int n, bool pad)
{
  size_t i = 0;
  int count = 0;
  while (i < s.size() && count < n) {
    i++;
    while (i < s.size() && ((uint8_t)s[i] & 0xC0) == 0x80) i++;
    count++;
  }
  std::string r = s.substr(0, i);
  if (pad) r.append((size_t)(n - count), ' ');
  return r;
}

void setPos(lv_obj_t *o, int x, int y)
{
  if (lv_obj_get_x(o) != x || lv_obj_get_y(o) != y) lv_obj_set_pos(o, x, y);
}

void borderColor(lv_obj_t *o, lv_color_t c)
{
  if (!lv_color_eq(lv_obj_get_style_border_color(o, LV_PART_MAIN), c)) lv_obj_set_style_border_color(o, c, 0);
}

void bgOpa(lv_obj_t *o, lv_opa_t opa)
{
  if (lv_obj_get_style_bg_opa(o, LV_PART_MAIN) != opa) lv_obj_set_style_bg_opa(o, opa, 0);
}

// The C64's border pulses with the music while it plays: loading stripes, 4 px each, more colors the louder it is.
const theme::Rgb LOAD[] = { rgb(53, 40, 121),   rgb(108, 94, 181), rgb(112, 164, 178), rgb(149, 149, 149),
                            rgb(154, 210, 132), rgb(184, 199, 111), rgb(111, 79, 37),  rgb(184, 105, 98) };

struct Pulse {
  int b;           // the border's width
  int phase = -1;  // 80 ms steps
  int n = 2;       // colors in the stripes
};

void pulseDraw(lv_event_t *e)
{
  lv_obj_t *obj = (lv_obj_t *)lv_event_get_current_target(e);
  auto *p = (Pulse *)lv_obj_get_user_data(obj);
  if (lv_event_get_code(e) == LV_EVENT_DELETE) {
    delete p;
    return;
  }
  lv_layer_t *layer = lv_event_get_layer(e);
  // LVGL makes a draw task of every fill, also of one outside the area being redrawn: only the stripes in it
  const lv_area_t clip = layer->_clip_area;
  lv_draw_fill_dsc_t d;
  lv_draw_fill_dsc_init(&d);
  const int b = p->b;
  auto fill = [&](const lv_area_t &a) {
    if (a.x1 <= clip.x2 && a.x2 >= clip.x1 && a.y1 <= clip.y2 && a.y2 >= clip.y1) lv_draw_fill(layer, &d, &a);
  };
  for (int y = std::max(0, (int)clip.y1 / 4 * 4); y < H && y <= clip.y2; y += 4) {
    d.color = C(LOAD[(y / 4 + p->phase) % p->n]);
    int y2 = std::min(y + 4, H) - 1;
    fill({ 0, y, b - 1, y2 });
    fill({ W - b, y, W - 1, y2 });
    if (y < b || y2 >= H - b) {  // the top and bottom rows of the border, between the sides
      int ya = y < b ? y : std::max(y, H - b), yb = y < b ? std::min(y2, b - 1) : y2;
      fill({ b, ya, W - b - 1, yb });
    }
  }
}

}  // namespace

struct RadioScreen {
  lv_obj_t *root = nullptr;
  Picture art;
  bool vfd = false, amiga = false, atari = false, c64 = false, companion = true;
  int right = 336;  // where the name, the line and the dial end
  lv_obj_t *channel = nullptr, *genre = nullptr, *stereo = nullptr, *time = nullptr, *name = nullptr, *line = nullptr;
  lv_obj_t *vol_label = nullptr, *vol[VOL_BARS] = {}, *vol_glow[VOL_BARS] = {};
  lv_obj_t *needle = nullptr, *needle_glow = nullptr;  // the dial's needle (the 2600's is one block)
  lv_obj_t *tracker = nullptr, *rows[2] = {};          // the Amiga's tracker rows instead of the dial
  uint32_t tick = 0, last_ms = 0;
  int row = -1;
  lv_obj_t *matrix = nullptr, *vis = nullptr, *pulse = nullptr;
  lv_obj_t *preset[RadioView::GROUPS] = {}, *preset_lbl[RadioView::GROUPS] = {};
  lv_obj_t *preset_lo[RadioView::GROUPS] = {};          // the Amiga's shaded edges (swap with the lit ones when chosen)
  // Inks.
  lv_color_t bright, dim, accent, green, line_ink, failed_ink, preset_fill, preset_ink;
  fx::DotLook small;
  int volume = -2, group = -1, station = -1, stations = -1;
  bool playing = false, failed = false, show_volume = false;
};

static void buildDial(RadioScreen *s, const theme::ThemeDef &t)
{
  lv_obj_t *r = s->root;
  const int right = s->right;
  if (s->amiga) {  // the tracker: the playing row in orange, the next one under it
    s->tracker = box(r, 16, 96, right - 4, 16, lv_color_make(255, 153, 0));
    fx::DotLook k = theme::textLook(t, Ink::Ink, 2);
    k.ink = lv_color_black();
    k.shadow = false;
    s->rows[0] = text(r, k, 16, 97);
    k.ink = lv_color_white();
    k.shadow = true;
    s->rows[1] = text(r, k, 16, 113);
    return;
  }
  if (s->c64) {  // the BASIC colors' stripes under the ticks
    static const theme::Rgb BARS[] = { rgb(53, 40, 121), rgb(108, 94, 181), rgb(112, 164, 178), rgb(255, 255, 255),
                                       rgb(112, 164, 178), rgb(108, 94, 181), rgb(53, 40, 121) };
    for (int y = 98; y < 124; y += 2) box(r, 16, y, right - 16 + 2, 2, C(BARS[((y - 98) / 2) % 7]));
  }
  for (int x = 16; x <= right; x += 8) {
    bool major = (x - 16) % 64 == 0;
    lv_color_t c = s->vfd     ? C(major ? t.pal.ink_dim : t.pal.ghost)
                   : s->atari ? (major ? lv_color_make(144, 144, 144) : lv_color_make(68, 68, 68))
                              : (major ? lv_color_white() : lv_color_make(112, 164, 178));
    box(r, x, major ? 106 : 110, s->atari ? 4 : major ? 2 : 1, major ? 10 : 6, c);
  }
  if (s->atari) {
    s->needle = box(r, 0, 100, 8, 22, lv_color_make(252, 252, 104));
  } else {
    s->needle_glow = box(r, 0, 100, 6, 22, s->vfd ? C(t.pal.accent_glow) : lv_color_black());
    s->needle = box(r, 0, 102, 2, 18, s->vfd ? C(t.pal.accent) : lv_color_white());
  }
}

static void buildPresets(RadioScreen *s, const theme::ThemeDef &t)
{
  for (int i = 0; i < RadioView::GROUPS; i++) {
    int x = PRESET_X + i * PRESET_PITCH;
    lv_obj_t *p;
    if (s->amiga) {
      p = bevel(s->root, x, PRESET_Y, PRESET_W, PRESET_H, t);
      s->preset_lo[i] = lv_obj_get_child(p, 0);
    } else {
      p = box(s->root, x, PRESET_Y, PRESET_W, PRESET_H, s->preset_fill, LV_OPA_TRANSP);
      if (!s->atari) {
        lv_obj_set_style_border_width(p, 1, 0);
        lv_obj_set_style_border_color(p, s->vfd ? C(t.pal.ghost) : lv_color_make(108, 94, 181), 0);
      }
    }
    s->preset[i] = p;
    fx::DotLook k = s->vfd ? theme::textLook(t, Ink::Ghost, 2) : s->small;
    if (!s->vfd) k.ink = s->preset_ink;
    s->preset_lbl[i] = fx::dotLabel(s->root, k);
    lv_obj_set_hidden(p, true);
    lv_obj_set_hidden(s->preset_lbl[i], true);
  }
}

RadioScreen *radioCreate(lv_obj_t *parent, const RadioView &v)
{
  const theme::ThemeDef &t = theme::current();
  auto *s = new RadioScreen;
  const theme::Id id = theme::currentId();
  s->vfd = id == theme::Id::Vfd;
  s->amiga = id == theme::Id::Amiga;
  s->atari = id == theme::Id::Atari;
  s->c64 = id == theme::Id::C64;
  s->companion = v.companion;
  s->right = v.companion ? 336 : 400;

  s->root = lv_obj_create(parent);
  lv_obj_remove_style_all(s->root);
  lv_obj_set_clickable(s->root, false);
  lv_obj_set_scrollable(s->root, false);
  lv_obj_set_size(s->root, W, H);
  lv_obj_add_style(s->root, &theme::styles().surface, 0);
  pictureInit(s->art, s->root);

  // The companion first: the Amiga's left panel overlaps its first columns and darkens them, as before.
  fx::DotMatrixLook m = { SLOT_C, SLOT_R, 3, 2, rgb565(t.pal.surface), rgb565(t.pal.surface), {}, {} };
  s->matrix = fx::dotMatrix(s->root, m);
  lv_obj_set_pos(s->matrix, SLOT_X, SLOT_Y);
  lv_obj_set_hidden(s->matrix, true);

  // The inks: the VFD's from its palette; the machines' from their palettes as the legacy page had them.
  if (s->vfd) {
    s->bright = C(t.pal.ink);
    s->dim = C(t.pal.ink_dim);
    s->accent = C(t.pal.accent);
    s->line_ink = s->dim;
    s->failed_ink = s->accent;
    s->small = theme::textLook(t, Ink::Dim, 2);
  } else {
    const lv_color_t peach = lv_color_make(252, 188, 148), orange = lv_color_make(255, 153, 0);
    s->bright = s->atari ? lv_color_make(236, 236, 236) : lv_color_white();
    s->dim = s->atari ? lv_color_make(144, 144, 144) : s->amiga ? lv_color_make(153, 153, 170) : lv_color_make(108, 94, 181);
    s->accent = s->amiga ? orange : s->atari ? peach : lv_color_make(184, 199, 111);
    s->green = s->atari ? lv_color_make(184, 252, 184) : lv_color_make(154, 210, 132);
    s->failed_ink = s->atari ? lv_color_make(224, 136, 136) : s->amiga ? orange : lv_color_make(154, 103, 89);
    s->line_ink = s->atari ? peach : s->amiga ? lv_color_white() : lv_color_make(149, 149, 149);
    s->preset_fill = s->amiga ? orange : s->atari ? peach : s->green;
    s->preset_ink = s->atari || s->amiga ? s->bright : lv_color_make(108, 94, 181);
    s->small = theme::textLook(t, Ink::Ink, 2);
  }

  if (s->amiga) {
    bevel(s->root, 8, 4, s->right + 6, 126, t);
    bevel(s->root, 422, 4, 210, 126, t);
  }

  // The top line.
  fx::DotLook k = s->small;
  if (s->vfd) {
    s->channel = text(s->root, theme::textLook(t, Ink::Dim, 2), 16, 10);
    s->genre = text(s->root, theme::textLook(t, Ink::Ink, 2), 96, 10);
    s->stereo = text(s->root, theme::textLook(t, Ink::Ghost, 2), 440, 10, "STEREO");
    s->time = text(s->root, theme::textLook(t, Ink::Dim, 2), 568, 10);
  } else {
    k.ink = s->amiga ? lv_color_make(255, 153, 0) : s->dim;
    s->channel = text(s->root, k, 16, 10);
    k.ink = s->accent;
    s->genre = text(s->root, k, 96, 10);
    k.ink = s->dim;
    s->stereo = text(s->root, k, 440, 10, "STEREO");
    k.ink = s->amiga ? lv_color_white() : s->dim;
    s->time = text(s->root, k, s->atari ? 568 : 549, 10);
  }

  // The name: the VFD's in big dots over its unlit cells, the machines' in their font at three times.
  if (s->vfd) {
    s->name = text(s->root, theme::textLook(t, Ink::Ink, 4, 3, true), 16, 36);
  } else {
    fx::DotLook n = theme::textLook(t, Ink::Ink, 3);
    n.ink = s->bright;
    s->name = text(s->root, n, 16, 38);
  }

  // What plays (rolls round when it is longer than the room), or the volume while it changes.
  k = s->small;
  k.ink = s->line_ink;
  s->line = text(s->root, k, 16, s->amiga ? 74 : 80);
  fx::dotLabelScroll(s->line, s->right + 12 - 16);
  fx::DotLook vl = s->vfd ? theme::textLook(t, Ink::Ink, 2) : s->small;
  if (!s->vfd) vl.ink = s->bright;
  s->vol_label = text(s->root, vl, 16, 78, v.volume_label.c_str());
  int end = 16 + fx::dotTextWidth(vl, v.volume_label.c_str()) + 10;
  for (int i = 0; i < VOL_BARS; i++) {
    if (s->vfd) s->vol_glow[i] = box(s->root, end + i * 12 - 1, 77, 10, 16, C(t.pal.halo));
    s->vol[i] = box(s->root, end + i * 12, 78, 8, 14, s->dim);
  }

  buildDial(s, t);

  fx::VisColors vc = { C(t.pal.ink), C(t.pal.halo), C(t.pal.accent), C(t.pal.accent_glow), C(t.pal.ghost),
                       C(t.pal.ink_dim), !s->atari, theme::textLook(t, Ink::Ghost, 2), theme::textLook(t, Ink::Dim, 2) };
  s->vis = fx::visualizer(s->root, vc);
  lv_obj_set_pos(s->vis, VIS_X, VIS_Y);

  buildPresets(s, t);

  if (s->c64 && t.border_w) {
    lv_obj_t *p = lv_obj_create(s->root);
    lv_obj_remove_style_all(p);
    lv_obj_set_clickable(p, false);
    lv_obj_set_size(p, W, H);
    lv_obj_set_user_data(p, new Pulse{ t.border_w });
    lv_obj_add_event_cb(p, pulseDraw, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_add_event_cb(p, pulseDraw, LV_EVENT_DELETE, nullptr);
    lv_obj_set_hidden(p, true);
    s->pulse = p;
  }
  return s;
}

bool radioFits(const RadioScreen *s, const RadioView &v) { return s->companion == v.companion; }

static void updatePulse(RadioScreen *s, const RadioView &v)
{
  if (!s->pulse) return;
  show(s->pulse, v.playing);
  if (!v.playing) return;
  auto *p = (Pulse *)lv_obj_get_user_data(s->pulse);
  int sum = 0;
  for (int i = 0; i < RadioView::BANDS; i++) sum += v.level[i];
  int n = std::clamp(2 + sum / 20, 2, 8), phase = (int)(lv_tick_get() / 80);
  if (n == p->n && phase == p->phase) return;
  p->n = n;
  p->phase = phase;
  const int b = p->b;  // the four strips only: the whole object's area is the screen
  const lv_area_t strips[4] = { { 0, 0, W - 1, b - 1 }, { 0, H - b, W - 1, H - 1 }, { 0, b, b - 1, H - b - 1 },
                                { W - b, b, W - 1, H - b - 1 } };
  for (const lv_area_t &a : strips) lv_obj_invalidate_area(s->pulse, &a);
}

static void updateTracker(RadioScreen *s, const RadioView &v)
{
  uint32_t now = lv_tick_get();
  if (v.playing && s->last_ms) s->tick += std::min<uint32_t>(200, now - s->last_ms);
  s->last_ms = now;
  int row = (int)((s->tick / 150) % 64);
  if (row == s->row) return;
  s->row = row;
  for (int k = 0; k < 2; k++) {
    int r = (row + k) % 64;
    char line[24];
    snprintf(line, sizeof(line), "%02X  %s %02d  %s", r, r % 3 ? "C-4" : "---", r % 16, r % 2 ? "A#3" : "F-2");
    fx::dotLabelText(s->rows[k], line);
  }
}

void radioUpdate(RadioScreen *s, const RadioView &v, const RadioArt &art)
{
  pictureSet(s->art, art.picture, art.picture_changed);
  show(s->matrix, art.companion != nullptr);
  if (art.companion) {
    if (s->amiga && art.picture) fx::dotMatrixBackdrop(s->matrix, art.picture + SLOT_Y * W + SLOT_X, W, art.picture_changed);
    fx::dotMatrixLook(s->matrix, s->vfd ? art.unlit : rgb565(theme::current().pal.surface), art.glow_key, art.glow);
    fx::dotMatrixSet(s->matrix, art.companion);
  }

  fx::dotLabelText(s->channel, v.channel.c_str());
  fx::dotLabelText(s->genre, v.genre.c_str());
  if (!s->vfd) setPos(s->genre, std::max(96, 16 + fx::dotTextWidth(s->small, v.channel.c_str()) + 14), 10 - 2 * s->small.p);
  fx::dotLabelText(s->time, v.time.c_str());
  if (s->playing != v.playing || s->station < 0) {
    if (s->vfd) setLook(s->stereo, theme::current(), v.playing ? Ink::Accent : Ink::Ghost);
    else fx::dotLabelInk(s->stereo, v.playing ? (s->amiga ? lv_color_white() : s->green) : s->dim, false, lv_color_black());
  }
  int cells = s->companion ? 13 : 16;
  fx::dotLabelText(s->name, fit(v.station, cells, s->vfd).c_str());

  bool vol = v.volume >= 0;
  show(s->line, !vol);
  show(s->vol_label, vol);
  for (int i = 0; i < VOL_BARS; i++) {
    show(s->vol[i], vol);
    if (s->vol_glow[i]) show(s->vol_glow[i], vol && v.volume >= (i + 1) * 5);
  }
  if (vol && v.volume != s->volume) {
    for (int i = 0; i < VOL_BARS; i++) {
      bool on = v.volume >= (i + 1) * 5;
      bgColor(s->vol[i], s->vfd ? C(on ? theme::current().pal.ink : theme::current().pal.ghost) : on ? s->accent : s->dim);
    }
  }
  s->volume = v.volume;
  if (!vol) {
    fx::dotLabelText(s->line, (s->vfd ? v.line : v.line_narrow).c_str());
    if (s->failed != v.failed || s->station < 0)
      fx::dotLabelInk(s->line, v.failed ? s->failed_ink : s->line_ink, s->vfd && v.failed, C(theme::current().pal.accent_glow));
  }

  if (s->amiga) {
    updateTracker(s, v);
  } else if (v.station_index != s->station || v.station_count != s->stations) {
    int nx = 16 + v.station_index * (s->right - 16) / std::max(v.station_count - 1, 1);
    if (s->atari) {
      setPos(s->needle, nx / 4 * 4 - 4, 100);
    } else {
      setPos(s->needle_glow, nx - 3, 100);
      setPos(s->needle, nx - 1, 102);
    }
  }

  fx::VisFrame f;
  f.look = (fx::VisLook)v.eq;
  memcpy(f.level, v.level, sizeof(f.level));
  memcpy(f.peak, v.peak, sizeof(f.peak));
  f.needle[0] = v.needle[0];
  f.needle[1] = v.needle[1];
  memcpy(f.trace, v.trace, sizeof(f.trace));
  fx::visualizerSet(s->vis, f);

  // The presets: the chosen one filled (the VFD's framed brighter, the Amiga's bevel pressed in).
  for (int i = 0; i < RadioView::GROUPS; i++) {
    bool on = i < v.groups, cur = i == v.group;
    show(s->preset[i], on);
    show(s->preset_lbl[i], on);
    if (!on) continue;
    std::string key = s->vfd ? v.genres[i] : fit(v.genres[i], 5, false);
    if (key != lv_label_get_text(fx::dotLabelMain(s->preset_lbl[i]))) {
      fx::dotLabelText(s->preset_lbl[i], key.c_str());
      int w = fx::dotTextWidth(s->small, key.c_str());
      setPos(s->preset_lbl[i], PRESET_X + i * PRESET_PITCH + (PRESET_W - w) / 2, 143 - 2 * s->small.p);
    }
    if (v.group == s->group && s->station >= 0) continue;
    const theme::ThemeDef &t = theme::current();
    if (s->vfd) {
      borderColor(s->preset[i], C(cur ? t.pal.ink_dim : t.pal.ghost));
      setLook(s->preset_lbl[i], t, cur ? Ink::Ink : Ink::Ghost);
    } else if (s->amiga) {  // chosen: orange and pressed in (the lit and shaded edges swap)
      fx::dotLabelInk(s->preset_lbl[i], cur ? lv_color_black() : s->preset_ink, false, lv_color_black());
      fx::dotLabelShadow(s->preset_lbl[i], !cur);
      bgColor(s->preset[i], cur ? s->preset_fill : lv_color_black());
      bgOpa(s->preset[i], cur ? LV_OPA_COVER : LV_OPA_50);
      borderColor(s->preset[i], cur ? lv_color_black() : C(t.panel_hi));
      borderColor(s->preset_lo[i], cur ? lv_color_white() : C(t.panel_lo));
    } else {
      fx::dotLabelInk(s->preset_lbl[i], cur ? lv_color_black() : s->preset_ink, false, lv_color_black());
      bgOpa(s->preset[i], cur ? LV_OPA_COVER : LV_OPA_TRANSP);
    }
  }
  s->group = v.group;
  s->station = v.station_index;
  s->stations = v.station_count;
  s->playing = v.playing;
  s->failed = v.failed;
  updatePulse(s, v);
}

void radioDelete(RadioScreen *s)
{
  lv_obj_delete(s->root);
  delete s;
}

}  // namespace ui::screens
