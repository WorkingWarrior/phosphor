#include "clock_screen.h"

#include <cmath>
#include <string>

#include "../fx/digits.h"
#include "../fx/dot_label.h"
#include "../fx/sprite.h"
#include "../runtime/runtime.h"
#include "../theme/styles.h"

namespace ui::screens {

using theme::Ink;
using theme::Id;

namespace {

const char *const BELL[] = { "...#...", "..###..", ".#####.", ".#####.", ".#####.", "#######", "...#..." };
const char *const ARROW[] = { "..#..", ".###.", "#.#.#", "..#..", "..#.." };
const char *const BOLT[] = { "..##", ".##.", "####", ".##.", "##.." };

constexpr int COL = 412, COL2 = 492;  // the right column's two text columns

lv_color_t C(theme::Rgb v) { return lv_color_hex(v); }

lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t c, lv_opa_t opa = LV_OPA_COVER)
{
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_clickable(o, false);
  lv_obj_set_scrollable(o, false);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, c, 0);
  lv_obj_set_style_bg_opa(o, opa, 0);
  return o;
}

// Text whose cells start at y, like the legacy kit's text(x, y): a dot font line starts two pitches above its cells.
lv_obj_t *text(lv_obj_t *parent, const fx::DotLook &look, int x, int y, const char *s = "")
{
  lv_obj_t *l = fx::dotLabel(parent, look, s);
  lv_obj_set_pos(l, x, y - 2 * look.p);
  return l;
}

void setInk(lv_obj_t *l, lv_color_t ink, bool glow = false, lv_color_t glow_c = lv_color_black())
{
  fx::dotLabelInk(l, ink, glow, glow_c);
}

// Only changes: setting a flag or a style invalidates the object even when nothing changes.
void show(lv_obj_t *o, bool on)
{
  if (lv_obj_is_hidden(o) == on) lv_obj_set_hidden(o, !on);
}

void bgColor(lv_obj_t *o, lv_color_t c)
{
  if (!lv_color_eq(lv_obj_get_style_bg_color(o, LV_PART_MAIN), c)) lv_obj_set_style_bg_color(o, c, 0);
}

// The 60 stops of the seconds around the screen edge, from the top middle clockwise.
void perimeter(int i, int &x, int &y)
{
  const int x0 = 4, y0 = 4, x1 = W - 5, y1 = H - 5;
  const float w = x1 - x0, h = y1 - y0, per = 2 * (w + h);
  float d = fmodf(w / 2 + i * per / 60, per);
  if (d < w) x = x0 + d, y = y0;
  else if ((d -= w) < h) x = x1, y = y0 + d;
  else if ((d -= h) < w) x = x1 - d, y = y1;
  else x = x0, y = y1 - (d - w);
}

// The VFD's faint marks at the empty stops: one object for all 60, drawn only where something under them changed.
void marksDraw(lv_event_t *e)
{
  const theme::ThemeDef &t = theme::current();
  lv_layer_t *layer = lv_event_get_layer(e);
  lv_draw_fill_dsc_t d;
  lv_draw_fill_dsc_init(&d);
  for (int i = 0; i < 60; i++) {
    int x, y, s = i % 5 ? 2 : 3;
    perimeter(i, x, y);
    d.color = C(i % 15 ? t.pal.ghost : t.pal.ink_dim);
    lv_area_t a = { x - 1, y - 1, x - 2 + s, y - 2 + s };
    lv_draw_fill(layer, &d, &a);
  }
}

}  // namespace

struct ClockScreen {
  Id id;
  bool machine, amiga, atari, c64;
  lv_obj_t *root = nullptr, *art = nullptr, *digits = nullptr;
  lv_obj_t *sec_glow = nullptr, *sec_dot = nullptr;
  // The right column (VFD, Amiga, 2600).
  lv_obj_t *al = nullptr, *period = nullptr, *weekday = nullptr, *date = nullptr, *arrow = nullptr, *new_lbl = nullptr;
  lv_obj_t *bell = nullptr, *bell_g1 = nullptr, *bell_g2 = nullptr, *alarm_lbl = nullptr, *alarm_time = nullptr;
  lv_obj_t *batt = nullptr, *batt_frame = nullptr, *batt_fill = nullptr, *batt_pct = nullptr, *bolt = nullptr;
  // The C64's BASIC screen.
  lv_obj_t *update = nullptr, *cursor = nullptr, *line = nullptr, *line_date = nullptr, *line_alarm = nullptr,
           *line_batt = nullptr, *line_bolt = nullptr;
  lv_image_dsc_t art_dsc = {};
  int second = -1, batt_w = -1;
};

static void buildColumn(ClockScreen *c, const theme::ThemeDef &t)
{
  lv_obj_t *r = c->root;
  const bool vfd = !c->machine;
  lv_color_t bright = C(t.pal.ink), dim = C(t.pal.ink_dim), hot = C(t.pal.accent);
  if (c->amiga) {  // a raised panel that darkens the picture to half (02: native styles, not a pixel pass)
    lv_obj_t *p = box(r, 402, 14, 230, 152, lv_color_black(), LV_OPA_50);
    lv_obj_set_style_border_color(p, C(t.panel_hi), 0);
    lv_obj_set_style_border_width(p, 2, 0);
    lv_obj_set_style_border_side(p, (lv_border_side_t)(LV_BORDER_SIDE_TOP | LV_BORDER_SIDE_LEFT), 0);
    lv_obj_t *q = box(p, -2, -2, 230, 152, lv_color_black(), LV_OPA_TRANSP);
    lv_obj_set_style_border_color(q, C(t.panel_lo), 0);
    lv_obj_set_style_border_width(q, 2, 0);
    lv_obj_set_style_border_side(q, (lv_border_side_t)(LV_BORDER_SIDE_BOTTOM | LV_BORDER_SIDE_RIGHT), 0);
  } else if (c->atari) {  // dark glass over the scene: 3/8 of it shows through
    box(r, 400, 0, 240, H, lv_color_black(), 160);
  }
  fx::DotLook small = theme::textLook(t, Ink::Dim, 2), big = theme::textLook(t, Ink::Ink, 3, 2);
  c->al = text(r, small, COL, 26, "AL");
  c->period = text(r, small, COL, 48);
  c->weekday = text(r, big, COL2, 26);
  c->date = text(r, vfd ? small : theme::textLook(t, Ink::Ink, 2), COL2, 54);
  box(r, COL2, 80, 132, c->atari ? 2 : 1, vfd ? C(t.pal.ghost) : dim);
  c->arrow = fx::sprite(r, ARROW, 5, 2, hot);
  lv_obj_set_pos(c->arrow, COL, 88);
  c->new_lbl = text(r, vfd ? small : theme::textLook(t, Ink::Accent, 2), 428, 88);
  if (vfd) {  // the lit bell glows: the same bell in the glow color one pixel up-left and down-right
    c->bell_g1 = fx::sprite(r, BELL, 7, 2, C(t.pal.accent_glow));
    lv_obj_set_pos(c->bell_g1, COL2 - 1, 93);
    c->bell_g2 = fx::sprite(r, BELL, 7, 2, C(t.pal.accent_glow));
    lv_obj_set_pos(c->bell_g2, COL2 + 1, 95);
  }
  c->bell = fx::sprite(r, BELL, 7, 2, hot);
  lv_obj_set_pos(c->bell, COL2, 94);
  c->alarm_lbl = text(r, small, 512, 96);
  if (vfd) {
    fx::DigitsLook dl = { { theme::DigitFace::Seg7, 24, 40, 5, 5 }, &t, false, false };
    c->alarm_time = fx::digits(r, dl);
    lv_obj_set_pos(c->alarm_time, COL2, 120);
    lv_obj_set_size(c->alarm_time, 132, 40);
  } else {
    c->alarm_time = text(r, theme::textLook(t, Ink::Dim, 3), COL2, 120);
  }
  // Battery: an outline with a nub, the fill by percent, the number, a bolt while charging.
  c->batt = box(r, COL, 122, 60, 46, lv_color_black(), LV_OPA_TRANSP);
  int bw = vfd ? 1 : 2;
  c->batt_frame = box(c->batt, 0, 0, 34, 18, lv_color_black(), LV_OPA_TRANSP);
  lv_obj_set_style_border_width(c->batt_frame, bw, 0);
  lv_obj_set_style_border_color(c->batt_frame, vfd ? dim : bright, 0);
  lv_obj_t *nub = box(c->batt, 34, vfd ? 5 : 6, vfd ? 3 : 4, 8, vfd ? dim : bright);
  lv_obj_set_user_data(c->batt_frame, nub);
  c->batt_fill = box(c->batt, vfd ? 3 : 4, vfd ? 3 : 4, 0, vfd ? 12 : 10, vfd ? dim : C(t.pal.plant));
  c->batt_pct = text(c->batt, vfd ? small : theme::textLook(t, Ink::Ink, 2), 0, 26);
  c->bolt = fx::sprite(c->batt, BOLT, 5, 2, hot);
  lv_obj_set_pos(c->bolt, vfd ? 42 : 44, 4);
}

static void buildBasic(ClockScreen *c, const theme::ThemeDef &t)
{
  lv_obj_t *r = c->root;
  fx::DotLook ink = theme::textLook(t, Ink::Ink, 2);
  text(r, ink, 30, 16, "READY.");
  c->update = text(r, theme::textLook(t, Ink::Dim, 2), 0, 16);
  c->cursor = box(r, 30, 32, 16, 16, C(t.pal.ink));
  // The bottom line: date, alarm, battery side by side, centered (a flex row: LVGL lays it out).
  c->line = lv_obj_create(r);
  lv_obj_remove_style_all(c->line);
  lv_obj_set_clickable(c->line, false);
  lv_obj_set_scrollable(c->line, false);
  lv_obj_set_size(c->line, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(c->line, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(c->line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(c->line, 48, 0);  // three character cells
  lv_obj_align(c->line, LV_ALIGN_TOP_MID, 0, 128 - 4);
  c->line_date = fx::dotLabel(c->line, ink);
  c->line_alarm = fx::dotLabel(c->line, ink);
  c->line_batt = fx::dotLabel(c->line, ink);
  c->line_bolt = fx::sprite(c->line, BOLT, 5, 2, C(t.pal.ink_dim));
  lv_obj_set_style_margin_left(c->line_bolt, 6 - 48, 0);
}

ClockScreen *clockCreate(lv_obj_t *parent)
{
  const theme::ThemeDef &t = theme::current();
  ClockScreen *c = new ClockScreen();
  c->id = theme::currentId();
  c->amiga = c->id == Id::Amiga;
  c->atari = c->id == Id::Atari;
  c->c64 = c->id == Id::C64;
  c->machine = c->amiga || c->atari || c->c64;

  c->root = lv_obj_create(parent);
  lv_obj_remove_style_all(c->root);
  lv_obj_set_clickable(c->root, false);
  lv_obj_set_scrollable(c->root, false);
  lv_obj_set_size(c->root, W, H);
  lv_obj_add_style(c->root, &theme::styles().surface, 0);

  c->art_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  c->art_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
  c->art_dsc.header.w = W;
  c->art_dsc.header.h = H;
  c->art_dsc.header.stride = W * 2;
  c->art_dsc.data_size = W * H * 2;
  c->art = lv_image_create(c->root);
  lv_obj_set_clickable(c->art, false);
  lv_obj_set_hidden(c->art, true);

  if (!c->c64) {
    if (!c->machine) {
      lv_obj_t *marks = lv_obj_create(c->root);
      lv_obj_remove_style_all(marks);
      lv_obj_set_clickable(marks, false);
      lv_obj_set_scrollable(marks, false);
      lv_obj_set_size(marks, W, H);
      lv_obj_add_event_cb(marks, marksDraw, LV_EVENT_DRAW_MAIN, nullptr);
    }
    buildColumn(c, t);
  } else {
    buildBasic(c, t);
  }

  fx::DigitsLook dl = {};
  dl.theme = &t;
  dl.ghosts = true;
  switch (t.digits.face) {
    case theme::DigitFace::Seg7: dl.geom = { theme::DigitFace::Seg7, 78, 124, 12, 12 }; break;
    case theme::DigitFace::ChromeBlock: dl.geom = { theme::DigitFace::ChromeBlock, 11, 124, 0, 2 }; break;
    case theme::DigitFace::FlatBlock: dl.geom = { theme::DigitFace::FlatBlock, 26, 120, 0, 12 }; break;
    case theme::DigitFace::BasicBlock: dl.geom = { theme::DigitFace::BasicBlock, 8, 56, 0, 0 }; break;
  }
  dl.centered = c->c64;  // the C64 centers its block digits on the screen
  c->digits = fx::digits(c->root, dl);
  if (c->c64) {
    lv_obj_set_pos(c->digits, 0, 56);
    lv_obj_set_size(c->digits, W, 56);
  } else {
    lv_obj_set_pos(c->digits, 20, 24);
    lv_obj_set_size(c->digits, 380, 124);
  }

  if (!c->c64) {  // the seconds
    if (!c->machine) c->sec_glow = box(c->root, 0, 0, 12, 12, C(t.pal.accent_glow));
    else if (c->amiga) c->sec_glow = box(c->root, 0, 0, 8, 8, lv_color_black());
    c->sec_dot = box(c->root, 0, 0, c->amiga ? 6 : 8, c->machine && !c->amiga ? 4 : (c->amiga ? 6 : 8), C(t.pal.accent));
  }
  if (t.border_w) {  // the theme's frame on top of everything
    lv_obj_t *f = box(c->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
    lv_obj_add_style(f, &theme::styles().frame, 0);
  }
  return c;
}

static void updateColumn(ClockScreen *c, const model::ClockView &v, const theme::ThemeDef &t)
{
  const bool vfd = !c->machine;
  lv_color_t bright = C(t.pal.ink), dim = C(t.pal.ink_dim), hot = C(t.pal.accent), ghost = C(t.pal.ghost);
  lv_color_t hot_glow = C(t.pal.accent_glow);
  if (vfd) {
    setInk(c->al, v.alarm_on ? hot : ghost, v.alarm_on, hot_glow);
    setInk(c->period, v.h24 ? ghost : dim);
  } else {
    setInk(c->al, v.alarm_on ? hot : dim);
  }
  fx::dotLabelText(c->period, v.period.c_str());
  const fx::DotLook wl = theme::textLook(t, Ink::Ink, 3, 2);
  // The machines spell the day out where it fits the column.
  const std::string &day = !vfd && fx::dotTextWidth(wl, v.weekday_long.c_str()) <= 138 ? v.weekday_long : v.weekday;
  fx::dotLabelText(c->weekday, day.c_str());
  fx::dotLabelText(c->date, v.date.c_str());
  if (!vfd) fx::dotLabelSpace(c->date, fx::dotTextWidth(theme::textLook(t, Ink::Ink, 2), v.date.c_str()) > 138 ? -2 : 0);

  bool update = !v.update.empty();
  show(c->arrow, update);
  show(c->new_lbl, update);
  if (update) fx::dotLabelText(c->new_lbl, v.new_label.c_str());

  lv_color_t alarm_c = v.alarm_lit ? hot : vfd ? ghost : hot_glow;
  fx::spriteColor(c->bell, alarm_c);
  if (c->bell_g1) {
    show(c->bell_g1, v.alarm_lit);
    show(c->bell_g2, v.alarm_lit);
  }
  setInk(c->alarm_lbl, alarm_c, vfd && v.alarm_lit, hot_glow);
  fx::dotLabelText(c->alarm_lbl, v.alarm_label.c_str());
  if (c->amiga) fx::dotLabelSpace(c->alarm_lbl, v.ringing ? -2 : 0);
  if (vfd) {
    fx::digitsSet(c->alarm_time, v.alarm_time.c_str(), v.alarm_on);
    fx::digitsOff(c->alarm_time, !v.alarm_on);
  } else {
    setInk(c->alarm_time, v.alarm_on ? hot : dim);
    fx::dotLabelText(c->alarm_time, v.alarm_time.c_str());
  }

  show(c->batt, v.battery >= 0);
  if (v.battery >= 0) {
    int pct = v.battery < 0 ? 0 : v.battery > 100 ? 100 : v.battery;
    bool low = pct <= 15 && (!vfd || !v.charging);
    int w = vfd ? 28 * pct / 100 : 26 * pct / 100;
    if (c->atari) w = w / 4 * 4;
    if (w != c->batt_w) {
      lv_obj_set_width(c->batt_fill, w);
      c->batt_w = w;
    }
    if (vfd) {
      lv_color_t ink = low ? hot : dim;
      if (!lv_color_eq(lv_obj_get_style_border_color(c->batt_frame, LV_PART_MAIN), ink)) lv_obj_set_style_border_color(c->batt_frame, ink, 0);
      bgColor((lv_obj_t *)lv_obj_get_user_data(c->batt_frame), ink);
      bgColor(c->batt_fill, ink);
    } else {
      bgColor(c->batt_fill, low ? hot : C(t.pal.plant));
    }
    char pct_s[8];
    snprintf(pct_s, sizeof(pct_s), "%d%%", pct);
    fx::dotLabelText(c->batt_pct, pct_s);
    show(c->bolt, v.charging);
  }
  (void)bright;
}

static void updateBasic(ClockScreen *c, const model::ClockView &v, const theme::ThemeDef &t)
{
  const int border = t.border_w;
  const fx::DotLook ink = theme::textLook(t, Ink::Ink, 2);
  bool update = !v.update.empty();
  show(c->update, update);
  if (update) {
    fx::dotLabelText(c->update, v.update_line.c_str());
    lv_obj_set_x(c->update, W - border - 24 - fx::dotTextWidth(ink, v.update_line.c_str()));
  }
  show(c->cursor, v.cursor);
  std::string date = v.date_line, alarm = v.ringing ? v.alarm_label : v.alarm_label + " " + v.alarm_time;
  std::string batt = v.battery >= 0 ? v.batt_label + std::to_string(v.battery) + "%" : "";
  const int cell = 16, available = W - 2 * (border + 24);
  auto width = [&](const std::string &s) { return fx::dotTextWidth(ink, s.c_str()); };
  if (width(date) + width(alarm) + 3 * cell + (batt.empty() ? 0 : width(batt) + 3 * cell) > available) batt.clear();
  if (width(date) + width(alarm) + 3 * cell > available) {  // cut the date to what fits
    int cells = available / cell - width(alarm) / cell - 3;
    std::string cut;
    const char *p = date.c_str(), *b = p;
    while (*p && cells-- > 0) fx::nextCodepoint(p);
    cut.assign(b, p - b);
    date = cut;
  }
  fx::dotLabelText(c->line_date, date.c_str());
  show(c->line_alarm, !v.ringing || v.alarm_lit);
  setInk(c->line_alarm, v.alarm_lit ? C(t.pal.ink_dim) : C(t.pal.ghost));
  fx::dotLabelText(c->line_alarm, alarm.c_str());
  show(c->line_batt, !batt.empty());
  fx::dotLabelText(c->line_batt, batt.c_str());
  show(c->line_bolt, !batt.empty() && v.charging);
}

void clockUpdate(ClockScreen *c, const model::ClockView &v, const uint16_t *art)
{
  const theme::ThemeDef &t = theme::current();
  show(c->art, art != nullptr);
  if (art) {
    c->art_dsc.data = (const uint8_t *)art;
    if (lv_image_get_src(c->art) != &c->art_dsc) lv_image_set_src(c->art, &c->art_dsc);
    lv_obj_invalidate(c->art);  // the scene moves: redrawn every frame, as the legacy page was
  }
  fx::digitsSet(c->digits, v.time.c_str());
  if (c->c64) {
    updateBasic(c, v, t);
    return;
  }
  updateColumn(c, v, t);
  if (v.second != c->second) {
    c->second = v.second;
    int x, y;
    perimeter(v.second, x, y);
    if (!c->machine) {
      lv_obj_set_pos(c->sec_glow, x - 6, y - 6);
      lv_obj_set_pos(c->sec_dot, x - 4, y - 4);
    } else if (c->amiga) {
      lv_obj_set_pos(c->sec_glow, x - 4, y - 4);
      lv_obj_set_pos(c->sec_dot, x - 3, y - 3);
    } else {
      lv_obj_set_pos(c->sec_dot, (x - 4) / 4 * 4, (y - 2) / 2 * 2);
    }
  }
}

void clockDelete(ClockScreen *c)
{
  if (!c) return;
  lv_obj_delete(c->root);
  delete c;
}

}  // namespace ui::screens
