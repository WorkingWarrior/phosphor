#include "system_screen.h"

#include <cstring>
#include <string>

#include "../fx/dot_font.h"
#include "../fx/dot_label.h"
#include "../fx/text_fit.h"
#include "kit.h"

namespace ui::screens {

using theme::Ink;

namespace {

constexpr int M = 20;           // the page margin
constexpr int TITLE_Y = 12;     // header title cells
constexpr int RULE_Y = 36;      // the line under the header
constexpr int BODY_Y = 46;      // the first line under it
constexpr int HINT_Y = 156;     // the bottom line's cells
constexpr int QR_SIDE = 112;    // the setup page's QR code, quiet zone included

struct Status {
  lv_obj_t *cell = nullptr, *fill = nullptr, *bars[3] = {};
  Text pct;
};

}  // namespace

struct SystemScreen {
  const theme::ThemeDef *t = nullptr;  // the theme it was built for
  SystemKind kind;
  lv_obj_t *root = nullptr;
  std::string key;  // the texts it was built from (message, notice, setup)
  Status status;
  bool has_status = false;
  Text label[model::InfoView::ROWS], value[model::InfoView::ROWS];
  int rows = 0, left_rows = 0;
  Picture picture;
};

namespace {

fx::Face face(const theme::ThemeDef &t) { return (fx::Face)t.text; }

// Centered at the largest pitch from max_p down that fits the width.
lv_obj_t *putCentered(lv_obj_t *parent, const theme::ThemeDef &t, Ink ink, int max_p, int y, const char *s, int room)
{
  fx::DotLook k = theme::textLook(t, ink, max_p);
  while (k.p > 1 && fx::dotTextWidth(k, s) > room) k = theme::textLook(t, ink, k.p - 1);
  lv_obj_t *l = text(parent, k, 0, y, s);
  int w = fitText(l, k, s, room);
  lv_obj_set_x(l, (W - w) / 2);
  return l;
}

// The board's status at the header's right end: Wi-Fi bars, the charge in percent and a battery cell.
void statusCreate(SystemScreen *s, const theme::ThemeDef &t)
{
  const int cell_x = W - M - 34, y = TITLE_Y - 1;
  s->status.cell = outline(s->root, cell_x, y, 30, 16, theme::inkColor(t, Ink::Ink), 2);
  box(s->root, cell_x + 30, y + 5, 3, 6, theme::inkColor(t, Ink::Ink));
  s->status.fill = box(s->root, cell_x + 4, y + 4, 22, 8, theme::inkColor(t, Ink::Ink));
  s->status.pct = label(s->root, t, Ink::Ink, 1, cell_x - 8, y + 4, Text::Right);
  for (int i = 0; i < 3; i++) {
    int h = 6 + i * 5;
    s->status.bars[i] = box(s->root, cell_x - 70 + i * 7, y + 16 - h, 5, h, theme::inkColor(t, Ink::Ghost));
  }
  s->has_status = true;
}

void statusUpdate(SystemScreen *s, const theme::ThemeDef &t, const model::StatusView &v)
{
  if (!s->has_status) return;
  int pct = v.batt_pct < 0 ? 0 : v.batt_pct > 100 ? 100 : v.batt_pct;
  setSize(s->status.fill, pct ? 1 + 21 * pct / 100 : 0, 8);
  bgColor(s->status.fill, theme::inkColor(t, v.charging ? Ink::Accent : Ink::Ink));
  setText(s->status.pct, t, std::to_string(pct) + "%", Ink::Ink);
  for (int i = 0; i < 3; i++) bgColor(s->status.bars[i], theme::inkColor(t, i < v.wifi_bars ? Ink::Ink : Ink::Ghost));
}

void header(SystemScreen *s, const theme::ThemeDef &t, const std::string &title)
{
  Text l = label(s->root, t, Ink::Accent, 2, M, TITLE_Y);
  l.room = W - 2 * M - 150;  // clear of the status
  setText(l, t, title, Ink::Accent);
  box(s->root, M, RULE_Y, W - 2 * M, 1, theme::inkColor(t, Ink::Dim));
  statusCreate(s, t);
}

void frame(SystemScreen *s, const theme::ThemeDef &t)
{
  if (!t.border_w) return;
  lv_obj_t *f = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
  lv_obj_add_style(f, &theme::styles().frame, 0);
}

// Lines fitted into the box (x0, y0, w, h) at the largest pitch up to max_p, the block centered vertically; centered
// across when center. accent_line: a line shown in the accent (the setup page's network name), or empty.
void fitted(lv_obj_t *parent, const theme::ThemeDef &t, const std::string &s, int x0, int y0, int w, int h, int max_p,
            bool center, const std::string &accent_line = std::string())
{
  fx::TextFit fit = fx::fitText(face(t), s.c_str(), w, h, max_p, 1);
  int lh = fx::dotLineHeight(face(t), fit.p);
  int y = y0 + (h - (int)fit.lines.size() * lh) / 2;
  if (center && fit.lines.size() > 2) center = false;  // a paragraph reads better ragged right
  for (const std::string &line : fit.lines) {
    if (!line.empty()) {
      Ink ink = !accent_line.empty() && line == accent_line ? Ink::Accent : Ink::Ink;
      fx::DotLook k = theme::textLook(t, ink, fit.p);
      lv_obj_t *l = fx::dotLabel(parent, k, line.c_str());
      int lw = fx::dotTextWidth(k, line.c_str());
      lv_obj_set_pos(l, center ? x0 + (w - lw) / 2 : x0, y);
    }
    y += lh;
  }
}

SystemScreen *make(lv_obj_t *parent, SystemKind kind)
{
  auto *s = new SystemScreen;
  s->kind = kind;
  s->root = screenRoot(parent);
  return s;
}

std::string keyOf(const model::MessageView &v) { return v.title + '\x1f' + v.text + '\x1f' + v.hint; }
std::string keyOf(const model::NoticeView &v) { return v.title + '\x1f' + v.line; }
std::string keyOf(const model::SetupView &v)
{
  std::string k = v.title + '\x1f' + v.network + '\x1f' + v.footer + '\x1f' + v.qr;
  for (const std::string &step : v.steps) k += '\x1f' + step;
  return k;
}

}  // namespace

SystemScreen *infoCreate(lv_obj_t *parent, const theme::ThemeDef &t)
{
  SystemScreen *s = make(parent, SystemKind::Info);
  s->t = &t;
  frame(s, t);
  return s;
}

void infoUpdate(SystemScreen *s, const model::InfoView &v)
{
  const theme::ThemeDef &t = *s->t;
  if (!s->has_status) {  // the rows are laid out once: the labels set the value column
    header(s, t, v.title);
    s->rows = v.rows < model::InfoView::ROWS ? v.rows : model::InfoView::ROWS;
    s->left_rows = v.left_rows;
    for (int col = 0; col < 2; col++) {
      int first = col ? s->left_rows : 0, last = col ? s->rows : s->left_rows;
      int x = col ? W / 2 + 10 : M, lw = 0;
      fx::DotLook k = theme::textLook(t, Ink::Dim, 1);
      for (int i = first; i < last; i++) {
        int w = fx::dotTextWidth(k, v.label[i].c_str());
        if (w > lw) lw = w;
      }
      int vx = x + lw + 10;
      for (int i = first; i < last; i++) {
        int y = BODY_Y + (i - first) * 19;
        s->label[i] = label(s->root, t, Ink::Dim, 1, x, y);
        setText(s->label[i], t, v.label[i], Ink::Dim);
        s->value[i] = label(s->root, t, Ink::Ink, 1, vx, y);
        s->value[i].room = (col ? W - M : W / 2 - 4) - vx;
      }
    }
    Text hint = label(s->root, t, Ink::Dim, 1, W / 2, HINT_Y, Text::Center);
    hint.room = W - 2 * M;
    setText(hint, t, v.hint, Ink::Dim);
  }
  for (int i = 0; i < s->rows; i++) setText(s->value[i], t, v.value[i], Ink::Ink);
  statusUpdate(s, t, v.status);
}

SystemScreen *messageCreate(lv_obj_t *parent, const theme::ThemeDef &t, const model::MessageView &v)
{
  SystemScreen *s = make(parent, SystemKind::Message);
  s->t = &t;
  s->key = keyOf(v);
  int top = 14;
  if (!v.title.empty()) {
    header(s, t, v.title);
    top = BODY_Y;
  }
  fitted(s->root, t, v.text, M, top, W - 2 * M, 148 - top, 4, true);
  Text hint = label(s->root, t, Ink::Dim, 1, W / 2, HINT_Y, Text::Center);
  hint.room = W - 2 * M;
  setText(hint, t, v.hint, Ink::Dim);
  frame(s, t);
  messageUpdate(s, v);
  return s;
}

void messageUpdate(SystemScreen *s, const model::MessageView &v) { statusUpdate(s, (*s->t), v.status); }

SystemScreen *noticeCreate(lv_obj_t *parent, const theme::ThemeDef &t, const model::NoticeView &v)
{
  SystemScreen *s = make(parent, SystemKind::Notice);
  s->t = &t;
  s->key = keyOf(v);
  putCentered(s->root, t, Ink::Ink, 5, 48, v.title.c_str(), W - 2 * M);
  putCentered(s->root, t, Ink::Dim, 2, 112, v.line.c_str(), W - 2 * M);
  frame(s, t);
  return s;
}

SystemScreen *setupCreate(lv_obj_t *parent, const theme::ThemeDef &t, const model::SetupView &v)
{
  SystemScreen *s = make(parent, SystemKind::Setup);
  s->t = &t;
  s->key = keyOf(v);
  Text title = label(s->root, t, Ink::Accent, 2, M, TITLE_Y);
  setText(title, t, v.title, Ink::Accent);
  box(s->root, M, RULE_Y, W - 2 * M, 1, theme::inkColor(t, Ink::Dim));

  const int qr_x = W - M - QR_SIDE, qr_y = RULE_Y + 6;
  std::string steps = v.steps[0] + "\n" + v.network;
  for (int i = 1; i < 4; i++) steps += "\n" + v.steps[i];
  fitted(s->root, t, steps, M, BODY_Y - 4, qr_x - M - 12, HINT_Y - BODY_Y, 2, false, v.network);
  Text footer = label(s->root, t, Ink::Dim, 1, M, HINT_Y);
  footer.room = qr_x - M - 12;
  setText(footer, t, v.footer, Ink::Dim);

  // Dark modules on a light square in every theme (the phone camera wants the usual contrast); the quiet zone inside.
  lv_obj_t *qr = lv_qrcode_create(s->root);
  lv_obj_set_pos(qr, qr_x, qr_y);
  lv_qrcode_set_size(qr, QR_SIDE);
  lv_qrcode_set_dark_color(qr, lv_color_black());
  lv_qrcode_set_light_color(qr, lv_color_white());
  lv_qrcode_set_quiet_zone(qr, true);
  if (lv_qrcode_update(qr, v.qr.c_str(), (uint32_t)v.qr.size()) != LV_RESULT_OK) lv_obj_set_hidden(qr, true);
  frame(s, t);
  return s;
}

SystemScreen *imageCreate(lv_obj_t *parent)
{
  SystemScreen *s = make(parent, SystemKind::Image);
  pictureInit(s->picture, s->root);
  return s;
}

void imageUpdate(SystemScreen *s, const uint16_t *px) { pictureSet(s->picture, px, true); }

SystemKind systemKind(const SystemScreen *s) { return s->kind; }
bool systemShows(const SystemScreen *s, const model::MessageView &v)
{
  return s && s->kind == SystemKind::Message && s->key == keyOf(v);
}
bool systemShows(const SystemScreen *s, const model::NoticeView &v)
{
  return s && s->kind == SystemKind::Notice && s->key == keyOf(v);
}
bool systemShows(const SystemScreen *s, const model::SetupView &v)
{
  return s && s->kind == SystemKind::Setup && s->key == keyOf(v);
}

void systemDelete(SystemScreen *s)
{
  lv_obj_delete(s->root);
  delete s;
}

}  // namespace ui::screens
