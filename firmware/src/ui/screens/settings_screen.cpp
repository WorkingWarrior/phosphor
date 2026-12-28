#include "settings_screen.h"

#include <string>
#include <utility>
#include <vector>

#include "../fx/dot_font.h"
#include "../fx/dot_label.h"
#include "../fx/sprite.h"
#include "../fx/text_fit.h"
#include "kit.h"

namespace ui::screens {

using theme::Ink;

namespace {

constexpr int LIST_X = 16, ROW_Y = 19, ROW_H = 30, ROWS = model::SettingsView::ROWS;
constexpr int DIV_X = 206;                    // the line between the list and the panel
constexpr int PX0 = 226, PX1 = 626;           // the panel
constexpr int ZONE_L = 300, ZONE_R = 552;     // tap zones: back left of this, next right of that
constexpr int VALUE_Y = 58;                   // the value's arrows
constexpr int HEAD_Y = 14;                    // the panel's top line
constexpr int LINES_Y = 42, LINES_H = 126;    // the lines' box under it (label tops)
constexpr int QR_BOX = 172;                   // the light square at the panel's right end (full height)

const char *const LEFT[] = { "...#", "..##", ".###", "####", ".###", "..##", "...#" };
const char *const RIGHT[] = { "#...", "##..", "###.", "####", "###.", "##..", "#..." };

fx::Face face(const theme::ThemeDef &t) { return (fx::Face)t.text; }

int glyphs(const std::string &s)
{
  int n = 0;
  for (char c : s) n += ((uint8_t)c & 0xC0) != 0x80;
  return n;
}

// Fits room at pitch k.p with its letters closed up by at most two pitches each (the wide faces' blank columns).
bool fitsClosed(const fx::DotLook &k, const std::string &s, int room)
{
  int n = glyphs(s);
  return fx::dotTextWidth(k, s.c_str()) - 2 * k.p * (n > 1 ? n - 1 : 0) <= room;
}

// A one-line text at the largest pitch from max_p down that fits room (closing up its letters as needed), placed left
// at x or centered on x.
lv_obj_t *line(lv_obj_t *parent, const theme::ThemeDef &t, Ink ink, int max_p, int min_p, const std::string &s, int x,
               int y, int room, bool center)
{
  fx::DotLook k = theme::textLook(t, ink, max_p);
  while (k.p > min_p && !fitsClosed(k, s, room)) k = theme::textLook(t, ink, k.p - 1);
  lv_obj_t *l = fx::dotLabel(parent, k, s.c_str());
  int w = fitText(l, k, s.c_str(), room);
  lv_obj_set_pos(l, center ? x - w / 2 : x, y);
  return l;
}

}  // namespace

struct SettingsScreen {
  const theme::ThemeDef *t = nullptr;  // the theme it was built for
  lv_obj_t *root = nullptr, *arrow = nullptr, *thumb = nullptr, *panel = nullptr, *qr_box = nullptr, *qr = nullptr;
  Text rows[ROWS];
  std::string panel_key;  // what the panel was built from
  std::string qr_text;    // what the QR code shows (kept apart: the signal line changes often, the code does not)
};

namespace {

std::string keyOf(const model::SettingsView &v)
{
  std::string k = std::to_string((int)v.panel) + '\x1f' + std::to_string(v.sel) + '\x1f';
  if (v.panel == model::SettingsView::Panel::Value)
    return k + v.what + '\x1f' + v.value + '\x1f' + v.note + '\x1f' + std::to_string((int)v.note_ink) + '\x1f' +
           std::to_string(v.meter);
  k += v.title + '\x1f' + v.corner + '\x1f' + (v.first_lit ? "1" : "0") + '\x1f' + (v.qr.empty() ? "" : "qr");
  for (const std::string &l : v.lines) k += '\x1f' + l;
  return k;
}

void valuePanel(lv_obj_t *p, const theme::ThemeDef &t, const model::SettingsView &v)
{
  line(p, t, Ink::Dim, 2, 1, v.what, PX0, HEAD_Y - 4, PX1 - PX0, false);
  lv_obj_t *a = fx::sprite(p, LEFT, 7, 3, theme::inkColor(t, Ink::Accent));
  lv_obj_set_pos(a, PX0, VALUE_Y + 3);
  a = fx::sprite(p, RIGHT, 7, 3, theme::inkColor(t, Ink::Accent));
  lv_obj_set_pos(a, PX1 - 12, VALUE_Y + 3);
  // the value centered between the arrows at the largest pitch that fits; a smaller one sits lower, as before
  fx::DotLook k = theme::textLook(t, Ink::Ink, 4);
  const int room = ZONE_R - ZONE_L + 40;
  while (k.p > 2 && fx::dotTextWidth(k, v.value.c_str()) > room) k = theme::textLook(t, Ink::Ink, k.p - 1);
  line(p, t, Ink::Ink, k.p, k.p, v.value, (PX0 + PX1) / 2, VALUE_Y + (4 - k.p) * 4 - 2 * k.p, room, true);
  if (v.meter >= 0) {
    const int x0 = (PX0 + PX1) / 2 - 119;
    for (int i = 0; i < 20; i++) box(p, x0 + i * 12, 120, 8, 14, theme::inkColor(t, v.meter >= (i + 1) * 5 ? Ink::Ink : Ink::Ghost));
  } else if (!v.note.empty()) {
    Ink ink = v.note_ink == model::SettingsView::NoteInk::Hot   ? Ink::Accent
              : v.note_ink == model::SettingsView::NoteInk::Lit ? Ink::Ink
                                                                : Ink::Dim;
    line(p, t, ink, 2, 1, v.note, (PX0 + PX1) / 2, 124 - 4, PX1 - PX0, true);
  }
}

// The title (and a corner text) and the lines, wrapped at the largest pitch up to 2 that fits under the title; the
// first line bright when it is the answer. With a QR code, the code takes the panel's right end.
void linesPanel(lv_obj_t *p, const theme::ThemeDef &t, const model::SettingsView &v)
{
  const bool qr = !v.qr.empty();
  const int right = qr ? PX1 - QR_BOX - 8 : PX1;
  int corner_w = 0;
  if (!v.corner.empty()) {
    fx::DotLook k = theme::textLook(t, Ink::Dim, 2);
    corner_w = fx::dotTextWidth(k, v.corner.c_str());
    lv_obj_t *c = fx::dotLabel(p, k, v.corner.c_str());
    lv_obj_set_pos(c, right - corner_w, HEAD_Y - 4);
  }
  line(p, t, Ink::Accent, 2, 1, v.title, PX0, HEAD_Y - 4, right - PX0 - (corner_w ? corner_w + 12 : 0), false);

  // Each line on one row (letters closed up as needed) or wrapped, at the largest pitch whose rows fit under the title.
  const int room = right - PX0;
  std::vector<std::pair<std::string, Ink>> rows;
  int fp = 2;
  for (; fp >= 1; fp--) {
    rows.clear();
    fx::DotLook k = theme::textLook(t, Ink::Dim, fp);
    for (int i = 0; i < 4; i++) {
      Ink ink = i == 0 && v.first_lit ? Ink::Ink : Ink::Dim;
      if (v.lines[i].empty() || fitsClosed(k, v.lines[i], room)) rows.push_back({ v.lines[i], ink });
      else
        for (const std::string &w : fx::wrapText(face(t), fp, v.lines[i].c_str(), room)) rows.push_back({ w, ink });
    }
    if ((int)rows.size() * fx::dotLineHeight(face(t), fp) <= LINES_H) break;
  }
  if (fp < 1) fp = 1;
  int lh = fx::dotLineHeight(face(t), fp);
  int pitch = (int)rows.size() <= 4 && lh < 28 ? 28 : lh;  // the old 28 px rows when the lines fit unwrapped
  for (int i = 0, y = LINES_Y; i < (int)rows.size() && y + lh <= LINES_Y + LINES_H + 4; i++, y += pitch) {
    if (rows[i].first.empty()) continue;
    fx::DotLook k = theme::textLook(t, rows[i].second, fp);
    lv_obj_t *l = fx::dotLabel(p, k, rows[i].first.c_str());
    fitText(l, k, rows[i].first.c_str(), room);
    lv_obj_set_pos(l, PX0, y);
  }

}

}  // namespace

SettingsScreen *settingsCreate(lv_obj_t *parent, const theme::ThemeDef &t)
{
  auto *s = new SettingsScreen;
  s->t = &t;
  s->root = screenRoot(parent);
  for (int r = 0; r < ROWS; r++) {
    s->rows[r] = label(s->root, t, Ink::Dim, 2, LIST_X + 18, ROW_Y + r * ROW_H);
    s->rows[r].room = DIV_X - (LIST_X + 18) - 4;
  }
  s->arrow = fx::sprite(s->root, RIGHT, 7, 2, theme::inkColor(t, Ink::Accent));
  box(s->root, DIV_X, 12, 1, H - 24, theme::inkColor(t, Ink::Ghost));
  s->thumb = box(s->root, DIV_X - 1, 12, 3, 10, theme::inkColor(t, Ink::Dim));
  s->panel = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
  // dark modules on a light square in every theme, full height (a phone reads it from arm's length)
  s->qr_box = box(s->root, PX1 - QR_BOX, 0, QR_BOX, QR_BOX, lv_color_white());
  s->qr = lv_qrcode_create(s->qr_box);
  lv_qrcode_set_size(s->qr, QR_BOX - 20);
  lv_qrcode_set_dark_color(s->qr, lv_color_black());
  lv_qrcode_set_light_color(s->qr, lv_color_white());
  lv_obj_set_pos(s->qr, 10, 10);
  lv_obj_set_hidden(s->qr_box, true);
  if (t.border_w) {
    lv_obj_t *f = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
    lv_obj_add_style(f, &theme::styles().frame, 0);
  }
  return s;
}

void settingsUpdate(SettingsScreen *s, const model::SettingsView &v)
{
  const theme::ThemeDef &t = *s->t;
  for (int r = 0; r < ROWS; r++) setText(s->rows[r], t, v.rows[r], v.top + r == v.sel ? Ink::Ink : Ink::Dim);
  setPos(s->arrow, LIST_X, ROW_Y + (v.sel - v.top) * ROW_H);
  if (v.count > 0) {
    int th = (H - 24) * ROWS / v.count, ty = 12 + (H - 24) * v.top / v.count;
    setPos(s->thumb, DIV_X - 1, ty);
    setSize(s->thumb, 3, th < (H - 24) ? th : H - 24);
  }
  if (v.qr != s->qr_text) {
    s->qr_text = v.qr;
    bool ok = !v.qr.empty() && lv_qrcode_update(s->qr, v.qr.c_str(), (uint32_t)v.qr.size()) == LV_RESULT_OK;
    show(s->qr_box, ok);
  }
  std::string key = keyOf(v);
  if (key == s->panel_key) return;
  s->panel_key = key;
  lv_obj_clean(s->panel);
  if (v.panel == model::SettingsView::Panel::Value) valuePanel(s->panel, t, v);
  else linesPanel(s->panel, t, v);
}

void settingsDelete(SettingsScreen *s)
{
  if (!s) return;
  lv_obj_delete(s->root);
  delete s;
}

SettingsGeometry settingsLayout() { return { DIV_X + 8, ROW_Y, ROW_H, (PX0 + PX1) / 2, ZONE_L, ZONE_R }; }

}  // namespace ui::screens
