#include "timer_screen.h"

#include <algorithm>

#include "../fx/digits.h"
#include "../fx/dot_label.h"
#include "../theme/styles.h"
#include "kit.h"

namespace ui::screens {

using theme::Ink;
using State = model::TimerView::State;

struct TimerScreen {
  lv_obj_t *root = nullptr, *digits = nullptr, *title = nullptr, *setting = nullptr, *state = nullptr, *bar = nullptr;
  lv_obj_t *buttons[5] = {}, *labels[5] = {};
  Picture art;
  bool vfd = false, c64 = false;
};

namespace {

const theme::Rgb C64_WASH[] = { theme::rgb(255, 255, 255), theme::rgb(154, 210, 132), theme::rgb(184, 199, 111),
                                theme::rgb(112, 164, 178) };
const theme::Rgb C64_HOT[] = { theme::rgb(184, 105, 98) };

constexpr int COL = 470, COL_W = W - COL;  // the information column, right of the rocket
constexpr int BAR_X = 20, BAR_Y = 122, BAR_W = 604, BAR_H = 4;
constexpr int BTN_X = 16, BTN_PITCH = 122, BTN_Y = 136, BTN_W = 116, BTN_H = 28;

// The legacy faces' timer digits: cells of 70x100 with 12 px between them, per digit face.
fx::DigitGeom geom(theme::DigitFace f)
{
  switch (f) {
    case theme::DigitFace::Seg7: return { f, 70, 100, 12, 12 };
    case theme::DigitFace::ChromeBlock: return { f, 9, 98, 0, 10 };
    case theme::DigitFace::FlatBlock: return { f, 23, 100, 0, 13 };
    case theme::DigitFace::BasicBlock: return { f, 9, 98, 0, 10 };
  }
  return { f, 70, 100, 12, 12 };
}

// The text the machines show bright: the C64's is its accent (the legacy BASIC green), the others' their ink.
Ink bright(const TimerScreen *s) { return s->c64 ? Ink::Accent : Ink::Ink; }

// A clipped column cell: long state lines are cut at the screen edge (the legacy page scrolled them).
lv_obj_t *cell(lv_obj_t *parent, int y, int h)
{
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_clickable(o, false);
  lv_obj_set_scrollable(o, false);
  lv_obj_set_pos(o, COL - 2, y);
  lv_obj_set_size(o, COL_W + 2, h);
  return o;
}

}  // namespace

TimerScreen *timerCreate(lv_obj_t *parent)
{
  const theme::ThemeDef &t = theme::current();
  auto *s = new TimerScreen;
  s->vfd = theme::currentId() == theme::Id::Vfd;
  s->c64 = theme::currentId() == theme::Id::C64;
  bool atari = theme::currentId() == theme::Id::Atari, amiga = theme::currentId() == theme::Id::Amiga;

  s->root = lv_obj_create(parent);
  lv_obj_remove_style_all(s->root);
  lv_obj_set_clickable(s->root, false);
  lv_obj_set_scrollable(s->root, false);
  lv_obj_set_size(s->root, W, H);
  lv_obj_add_style(s->root, &theme::styles().surface, 0);
  pictureInit(s->art, s->root);

  // The C64's timer digits are the light BASIC wash with a dark rim (its clock digits are the plain BASIC blue).
  static theme::ThemeDef c64_timer;
  const theme::ThemeDef *dt = &t;
  if (s->c64) {
    c64_timer = t;
    c64_timer.digits = { theme::DigitFace::BasicBlock, C64_WASH, 4, C64_HOT, 1, 4, 0x000000, 2 };
    dt = &c64_timer;
  }
  fx::DigitsLook dl = { geom(t.digits.face), dt, false, true };
  s->digits = fx::digits(s->root, dl);
  lv_obj_set_pos(s->digits, 20, 12);
  lv_obj_set_size(s->digits, 420 - 20, 100);

  if (atari) box(s->root, 466, 0, 174, 118, lv_color_black(), 160);  // the shade under the column (legacy MachineShade)
  s->title = text(cell(s->root, 0, 50), theme::textLook(t, bright(s), 3, 2), 2, 16);
  s->setting = text(cell(s->root, 40, 34), theme::textLook(t, Ink::Dim, 2), 2, 10);
  s->state = text(cell(s->root, 74, 34), theme::textLook(t, Ink::Ghost, 2), 2, 10);
  fx::dotLabelScroll(s->setting, COL_W - 4);  // long lines roll round, as the legacy column scrolled them
  fx::dotLabelScroll(s->state, COL_W - 4);

  // Progress: an lv_bar, the track in the ghost, the indicator in the accent (VFD) or the bright text color.
  s->bar = lv_bar_create(s->root);
  lv_obj_remove_style_all(s->bar);
  lv_obj_set_clickable(s->bar, false);
  lv_obj_set_pos(s->bar, BAR_X, BAR_Y);
  lv_obj_set_size(s->bar, BAR_W, BAR_H);
  lv_bar_set_range(s->bar, 0, 1000);
  lv_obj_set_style_bg_opa(s->bar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(s->bar, C(t.pal.ghost), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(s->bar, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(s->bar, s->vfd ? C(t.pal.accent) : theme::inkColor(t, bright(s)), LV_PART_INDICATOR);
  if (t.glow) {
    lv_obj_set_style_outline_color(s->bar, C(t.pal.accent_glow), LV_PART_INDICATOR);
    lv_obj_set_style_outline_width(s->bar, 1, LV_PART_INDICATOR);
  }

  // The machines put the buttons on a black strip inside the border.
  if (!s->vfd) box(s->root, t.border_w, 132, W - 2 * t.border_w, 40, lv_color_black());
  for (int i = 0; i < 5; i++) {
    lv_obj_t *b = lv_obj_create(s->root);
    lv_obj_remove_style_all(b);
    lv_obj_set_clickable(b, false);  // touch goes through model/ (the legacy zones), not LVGL objects yet
    lv_obj_set_scrollable(b, false);
    lv_obj_set_pos(b, BTN_X + i * BTN_PITCH, BTN_Y);
    lv_obj_set_size(b, BTN_W, BTN_H);
    bool reset = i == 4;
    if (amiga) {  // the Workbench bevel
      lv_obj_add_style(b, &theme::styles().panel, 0);
    } else {
      lv_obj_set_style_border_width(b, 1, 0);
      lv_obj_set_style_border_color(b, s->vfd ? C(reset ? t.pal.ghost : t.pal.ink_dim)
                                              : theme::inkColor(t, reset ? Ink::Dim : bright(s)), 0);
    }
    s->buttons[i] = b;
    s->labels[i] = fx::dotLabel(b, theme::textLook(t, reset ? Ink::Dim : s->vfd ? Ink::Ink : bright(s), 2));
    lv_obj_align(s->labels[i], LV_ALIGN_CENTER, 0, 0);
  }
  return s;
}

void timerUpdate(TimerScreen *s, const model::TimerView &v, const uint16_t *art, bool art_changed)
{
  const theme::ThemeDef &t = theme::current();
  pictureSet(s->art, art, art_changed);

  bool done = v.state == State::Done;
  show(s->digits, s->vfd || v.digits_lit);  // the VFD blinks to ghosts, the machines to nothing
  fx::digitsSet(s->digits, s->vfd && !v.digits_lit ? "" : v.digits.c_str(), done);

  fx::dotLabelText(s->title, v.title.c_str());
  fx::dotLabelText(s->setting, v.setting.c_str());
  fx::dotLabelText(s->state, v.state_line.c_str());
  Ink ink = v.state == State::Running ? bright(s) : v.state == State::Paused ? Ink::Dim
          : done ? Ink::Accent : s->vfd ? Ink::Ghost : Ink::Dim;
  setLook(s->state, t, ink);
  show(s->state, v.state_lit);

  if (lv_bar_get_value(s->bar) != v.progress) lv_bar_set_value(s->bar, std::clamp(v.progress, 0, 1000), LV_ANIM_OFF);
  for (int i = 0; i < 5; i++) {
    if (!v.buttons[i]) continue;
    fx::dotLabelText(s->labels[i], v.buttons[i]);
  }
}

void timerDelete(TimerScreen *s)
{
  lv_obj_delete(s->root);
  delete s;
}

}  // namespace ui::screens
