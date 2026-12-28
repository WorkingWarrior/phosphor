#include "weather_screen.h"

#include <algorithm>

#include "../fx/digits.h"
#include "../fx/dot_label.h"
#include "../fx/dot_matrix.h"
#include "../fx/sprite.h"
#include "kit.h"

namespace ui::screens {

using theme::Ink;
using model::Sky;

struct WeatherScreen {
  const theme::ThemeDef *t = nullptr;  // the theme it was built for
  lv_obj_t *root = nullptr, *matrix = nullptr, *digits = nullptr, *degree = nullptr;
  lv_obj_t *cond_big = nullptr, *cond_small = nullptr, *hum = nullptr, *wind = nullptr, *compact = nullptr;
  struct Day {
    lv_obj_t *icon = nullptr, *name = nullptr, *temp = nullptr, *ring = nullptr;
    Sky sky = Sky::Unknown;
  } days[3];
  Picture art;
  bool vfd = false;
  fx::DotLook big, small, second;
  lv_color_t ink, accent;
};

namespace {

constexpr int SKY_X = 232, SKY_C = 100, SKY_R = 34;
constexpr int DAY_X = 268, DAY_PITCH = 122, DAY_Y = 148;
constexpr int READ_MIN_X = 140, READ_END = 262;  // the reading lines sit beside a short condition, before the days

// The next days' pictograms, 9 x 5 dots at 2 px (the VFD's; the machines drew their own rectangles before).
const char *const SUN[] = { ".#..#..#.", "..#####..", "#.#####.#", "..#####..", ".#..#..#." };
const char *const PART[] = { "..#......", "#.###....", ".####.##.", "#.##....#", "..#######" };
const char *const CLOUD[] = { "...###...", ".##...##.", "#.......#", "#########", "........." };
const char *const FOG[] = { "#########", ".........", ".#######.", ".........", "#########" };
const char *const RAIN[] = { "...###...", ".##...##.", "#########", ".#..#..#.", "#..#..#.." };
const char *const SNOW[] = { "...###...", ".##...##.", "#########", ".#..#..#.", "...#..#.." };
const char *const STORM[] = { "...###...", ".##...##.", "#########", "....##...", "...##...." };

const char *const *icon(Sky s)
{
  switch (s) {
    case Sky::Clear: return SUN;
    case Sky::PartCloud: return PART;
    case Sky::Fog: return FOG;
    case Sky::Drizzle: case Sky::Rain: case Sky::Shower: return RAIN;
    case Sky::Snow: return SNOW;
    case Sky::Storm: return STORM;
    default: return CLOUD;
  }
}

// The temperature digits: two cells of 56 x 92, 10 px apart, in the theme's digit face.
fx::DigitGeom geom(theme::DigitFace f)
{
  switch (f) {
    case theme::DigitFace::Seg7: return { f, 56, 92, 10, 10 };
    case theme::DigitFace::ChromeBlock: return { f, 7, 92, 0, 10 };
    case theme::DigitFace::FlatBlock: return { f, 19, 92, 0, 10 };
    case theme::DigitFace::BasicBlock: return { f, 7, 92, 0, 10 };
  }
  return { f, 56, 92, 10, 10 };
}

// A ring (the degree sign) of size px with a border b; the machines give it a dark rim against the light skies.
lv_obj_t *ring(lv_obj_t *parent, int size, int b, lv_color_t ink, bool rim, bool glow, lv_color_t glow_c)
{
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_clickable(o, false);
  lv_obj_set_scrollable(o, false);
  lv_obj_set_size(o, size, size);
  lv_obj_set_style_border_width(o, b, 0);
  lv_obj_set_style_border_color(o, ink, 0);
  if (rim || glow) {
    lv_obj_set_style_outline_width(o, rim ? 2 : 1, 0);
    lv_obj_set_style_outline_color(o, rim ? lv_color_black() : glow_c, 0);
  }
  return o;
}

}  // namespace

WeatherScreen *weatherCreate(lv_obj_t *parent, const theme::ThemeDef &t)
{
  auto *s = new WeatherScreen;
  s->t = &t;
  s->vfd = theme::currentId() == theme::Id::Vfd;
  bool atari = theme::currentId() == theme::Id::Atari;

  s->root = lv_obj_create(parent);
  lv_obj_remove_style_all(s->root);
  lv_obj_set_clickable(s->root, false);
  lv_obj_set_scrollable(s->root, false);
  lv_obj_set_size(s->root, W, H);
  lv_obj_add_style(s->root, &theme::styles().surface, 0);
  pictureInit(s->art, s->root);

  if (atari) box(s->root, 0, 120, W, 52, lv_color_black());  // the 2600 reads its lines off a black strip

  // The texts: the VFD in its inks; the machines in white and a light secondary color, with a dark rim (the glow layer
  // in black) so they read on the light sky pictures. The 2600's strip is black already.
  if (s->vfd) {
    s->ink = C(t.pal.ink);
    s->accent = C(t.pal.accent);
    s->big = theme::textLook(t, Ink::Ink, 3, 2);
    s->small = theme::textLook(t, Ink::Ink, 2);
    s->second = theme::textLook(t, Ink::Dim, 2);
  } else {
    s->ink = lv_color_make(236, 236, 236);
    s->accent = atari ? lv_color_make(252, 188, 148) : lv_color_make(255, 153, 0);
    lv_color_t second = atari ? lv_color_make(252, 188, 148) : lv_color_make(136, 204, 255);
    s->big = theme::textLook(t, Ink::Ink, 3);
    s->big.ink = s->ink;
    s->big.shadow = false;
    s->big.glow = !atari;
    s->big.glow_c = lv_color_black();
    s->small = s->big;
    s->small.p = s->small.d = 2;
    s->second = s->small;
    s->second.ink = second;
  }

  if (s->vfd) {
    lv_color32_t b = lv_color_to_32(C(t.pal.surface), LV_OPA_COVER);
    uint16_t surface = (uint16_t)(((b.red >> 3) << 11) | ((b.green >> 2) << 5) | (b.blue >> 3));
    fx::DotMatrixLook m = { SKY_C, SKY_R, 4, 3, surface, 0, {}, {} };
    s->matrix = fx::dotMatrix(s->root, m);  // the dot colors come with the cells (weatherUpdate)
    lv_obj_set_pos(s->matrix, SKY_X, 0);
  }

  fx::DigitsLook dl = { geom(t.digits.face), &readingDigits(t), false, true };
  s->digits = fx::digits(s->root, dl);
  lv_obj_set_pos(s->digits, 20, 22);
  lv_obj_set_size(s->digits, 200, 92);
  s->degree = ring(s->root, 18, 4, s->ink, !s->vfd && !atari, s->vfd, C(t.pal.halo));

  s->cond_big = text(s->root, s->big, 20, 132);
  s->cond_small = text(s->root, s->small, 20, 126);
  s->hum = text(s->root, s->second, READ_MIN_X, 126);
  s->wind = text(s->root, s->second, READ_MIN_X, 150);
  s->compact = text(s->root, s->second, 20, 150);

  for (int i = 0; i < 3; i++) {
    WeatherScreen::Day &d = s->days[i];
    int x = DAY_X + i * DAY_PITCH;
    d.icon = fx::sprite(s->root, CLOUD, 5, 2, s->ink);
    lv_obj_set_pos(d.icon, x, DAY_Y + 1);
    d.name = text(s->root, s->second, x + 26, DAY_Y);
    d.temp = text(s->root, s->small, x + 72, DAY_Y);
    d.ring = ring(s->root, 6, 2, s->ink, !s->vfd && !atari, false, lv_color_black());
  }
  return s;
}

void weatherUpdate(WeatherScreen *s, const model::WeatherView &v, const WeatherArt &art)
{
  pictureSet(s->art, art.picture, art.picture_changed);
  if (s->matrix && art.sky) {
    // The cells carry the legacy palette's colors; the matrix's unlit and glow colors follow them.
    fx::dotMatrixLook(s->matrix, art.sky_unlit, art.glow_key, art.glow);
    fx::dotMatrixSet(s->matrix, art.sky);
  }

  fx::digitsSet(s->digits, v.temp.c_str());
  fx::digitsOff(s->digits, !v.valid);
  int dw = fx::digitsWidth(geom((*s->t).digits.face), v.temp.c_str());
  setPos(s->degree, 20 + dw + 8, 20);

  // A short condition in big letters with the readings beside it; a long one takes the line, the readings under it.
  int read_x = std::max(READ_MIN_X, 20 + fx::dotTextWidth(s->big, v.condition.c_str()) + 12);
  int read_w = std::max(fx::dotTextWidth(s->second, v.hum_line.c_str()), fx::dotTextWidth(s->second, v.wind_line.c_str()));
  bool split = read_x + read_w <= READ_END;
  fx::dotLabelText(s->cond_big, v.condition.c_str());
  fx::dotLabelText(s->cond_small, v.condition.c_str());
  fx::dotLabelText(s->hum, v.hum_line.c_str());
  fx::dotLabelText(s->wind, v.wind_line.c_str());
  fx::dotLabelText(s->compact, v.compact_line.c_str());
  setPos(s->hum, read_x, 126 - 2 * s->second.p);
  setPos(s->wind, read_x, 150 - 2 * s->second.p);
  show(s->cond_big, split);
  show(s->cond_small, !split);
  show(s->hum, split && v.valid);
  show(s->wind, split && v.valid);
  show(s->compact, !split && v.valid);

  for (int i = 0; i < 3; i++) {
    WeatherScreen::Day &d = s->days[i];
    const model::WeatherView::Day &m = v.days[i];
    show(d.icon, m.shown);
    show(d.name, m.shown);
    show(d.temp, m.shown);
    show(d.ring, m.shown);
    if (!m.shown) continue;
    if (d.sky != m.sky) {
      d.sky = m.sky;
      fx::spriteRows(d.icon, icon(m.sky), 5);
    }
    fx::spriteColor(d.icon, m.sky == Sky::Clear ? s->accent : s->ink);
    fx::dotLabelText(d.name, m.name.c_str());
    fx::dotLabelText(d.temp, m.t_max.c_str());
    int x = DAY_X + i * DAY_PITCH;
    int tx = std::max(x + 72, x + 26 + fx::dotTextWidth(s->second, m.name.c_str()) + 8);
    setPos(d.temp, tx, DAY_Y - 2 * s->small.p);
    setPos(d.ring, tx + fx::dotTextWidth(s->small, m.t_max.c_str()) + 2, DAY_Y);
  }
}

void weatherDelete(WeatherScreen *s)
{
  lv_obj_delete(s->root);
  delete s;
}

// ---------------------------------------------------------------------------------------------------------------------
// The forecast view
// ---------------------------------------------------------------------------------------------------------------------

struct ForecastScreen {
  const theme::ThemeDef *t = nullptr;  // the theme it was built for
  struct Col {
    lv_obj_t *icon = nullptr;
    Text name, hi, lo, rain, none;
  } cols[3];
  lv_obj_t *root = nullptr;
};

ForecastScreen *forecastCreate(lv_obj_t *parent, const theme::ThemeDef &t)
{
  auto *s = new ForecastScreen;
  s->t = &t;
  s->root = screenRoot(parent);
  for (int i = 0; i < 3; i++) {
    ForecastScreen::Col &c = s->cols[i];
    const int cx = 106 + i * 214;
    if (i) box(s->root, cx - 107, 14, 1, 144, theme::inkColor(t, Ink::Ghost));
    c.name = label(s->root, t, Ink::Dim, 3, cx, 12, Text::Center);
    c.icon = fx::sprite(s->root, CLOUD, 5, 6, theme::inkColor(t, Ink::Ink));
    lv_obj_set_pos(c.icon, cx - 27, 52);
    c.hi = label(s->root, t, Ink::Ink, 4, cx - 36, 100, Text::Center);
    c.lo = label(s->root, t, Ink::Dim, 3, cx + 56, 108, Text::Center);
    c.rain = label(s->root, t, Ink::Dim, 2, cx, 142, Text::Center);
    c.none = label(s->root, t, Ink::Ghost, 3, cx, 70, Text::Center);
    for (Text *l : { &c.name, &c.rain, &c.none }) l->room = 200;
    c.hi.room = 120;
    c.lo.room = 80;
  }
  if (t.border_w) {
    lv_obj_t *f = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
    lv_obj_add_style(f, &theme::styles().frame, 0);
  }
  return s;
}

void forecastUpdate(ForecastScreen *s, const model::WeatherView &v)
{
  const theme::ThemeDef &t = *s->t;
  for (int i = 0; i < 3; i++) {
    ForecastScreen::Col &c = s->cols[i];
    const model::WeatherView::Day &d = v.days[i];
    setText(c.none, t, d.shown ? "" : "--", Ink::Ghost);
    setText(c.name, t, d.shown ? d.name : "", Ink::Dim);
    setText(c.hi, t, d.shown ? d.t_max + "\xc2\xb0" : "", Ink::Ink);
    setText(c.lo, t, d.shown ? d.t_min + "\xc2\xb0" : "", Ink::Dim);
    setText(c.rain, t, d.shown ? d.rain : "", d.rain_hot ? Ink::Accent : Ink::Dim);
    show(c.icon, d.shown);
    if (!d.shown) continue;
    fx::spriteRows(c.icon, icon(d.sky), 5);
    fx::spriteColor(c.icon, theme::inkColor(t, d.sky == Sky::Clear ? Ink::Accent : Ink::Ink));
  }
}

void forecastDelete(ForecastScreen *s)
{
  if (!s) return;
  lv_obj_delete(s->root);
  delete s;
}

}  // namespace ui::screens
