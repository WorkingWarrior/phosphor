#pragma once
// The Tools and Play menus (batch 3c): one tile per app (its icon and name) in the theme's colors. The tap's hit test
// stays with the app registry (main/pages/Apps: the same tile geometry). Internal to ui/screens.
#include "lvgl.h"
#include "../../model/views.h"
#include "../theme/theme_def.h"

namespace ui::screens {

struct MenuScreen;
MenuScreen *menuCreate(lv_obj_t *parent, const theme::ThemeDef &t, const model::MenuView &v);
// The same tiles (a rebuild otherwise: another menu, or the list changed).
bool menuFits(const MenuScreen *s, const model::MenuView &v);
void menuDelete(MenuScreen *s);

// The tile geometry the registry's hit test shares: tile i of n.
constexpr int TILE_Y = 14, TILE_H = 144, TILE_GAP = 8, TILE_EDGE = 18, TILE_MAX_W = 116;
inline void tileSpan(int i, int n, int &x, int &w)
{
  w = (640 - 2 * TILE_EDGE - TILE_GAP * (n - 1)) / n;
  if (w > TILE_MAX_W) w = TILE_MAX_W;
  x = (640 - (n * w + (n - 1) * TILE_GAP)) / 2 + i * (w + TILE_GAP);
}

}  // namespace ui::screens
