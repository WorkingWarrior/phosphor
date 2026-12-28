#include "menu_screen.h"

#include <cstring>

#include "../fx/sprite.h"
#include "kit.h"

namespace ui::screens {

using theme::Ink;

struct MenuScreen {
  const theme::ThemeDef *t = nullptr;  // the theme it was built for
  lv_obj_t *root = nullptr;
  model::MenuView view;
};

MenuScreen *menuCreate(lv_obj_t *parent, const theme::ThemeDef &t, const model::MenuView &v)
{
  auto *s = new MenuScreen;
  s->t = &t;
  s->view = v;
  s->root = screenRoot(parent);
  // the C64's tiles are its light purple with the icon and name in its BASIC accent (its ink is that purple); the
  // others' tiles the unlit ghost with the ink
  bool c64 = theme::currentId() == theme::Id::C64;
  lv_color_t fill = C(c64 ? t.pal.halo : t.pal.ghost);
  Ink bright = c64 ? Ink::Accent : Ink::Ink;
  int n = v.n < model::MenuView::MAX ? v.n : model::MenuView::MAX;
  for (int i = 0; i < n; i++) {
    const model::MenuView::Tile &tile = v.tiles[i];
    int x, w;
    tileSpan(i, n, x, w);
    lv_obj_t *b = box(s->root, x, TILE_Y, w, TILE_H, fill);
    lv_obj_set_style_border_color(b, C(t.pal.ink_dim), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    if (tile.icon && tile.icon_rows) {
      int iw = (int)strlen(tile.icon[0]) * 4, ih = tile.icon_rows * 4;
      int ix = (w - iw) / 2, iy = 26 + (48 - ih) / 2;
      if (t.glow) {  // the VFD's halo: the icon one pixel off on each side
        static const int8_t OFF[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
        for (const auto &o : OFF) lv_obj_set_pos(fx::sprite(b, tile.icon, tile.icon_rows, 4, C(t.pal.halo)), ix + o[0], iy + o[1]);
      }
      lv_obj_set_pos(fx::sprite(b, tile.icon, tile.icon_rows, 4, theme::inkColor(t, bright)), ix, iy);
    }
    fx::DotLook look = theme::textLook(t, bright, 2);
    lv_obj_t *l = text(b, look, 0, TILE_H - 36, tile.name);
    // a name wider than the tile (the Amiga's wide letters) closes up its letters
    lv_obj_set_x(l, (w - fitText(l, look, tile.name, w - 8)) / 2);
  }
  if (t.border_w) {
    lv_obj_t *f = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
    lv_obj_add_style(f, &theme::styles().frame, 0);
  }
  return s;
}

bool menuFits(const MenuScreen *s, const model::MenuView &v)
{
  if (!s || s->view.n != v.n) return false;
  for (int i = 0; i < v.n && i < model::MenuView::MAX; i++)
    if (s->view.tiles[i].icon != v.tiles[i].icon || strcmp(s->view.tiles[i].name, v.tiles[i].name) != 0) return false;
  return true;
}

void menuDelete(MenuScreen *s)
{
  if (!s) return;
  lv_obj_delete(s->root);
  delete s;
}

}  // namespace ui::screens
