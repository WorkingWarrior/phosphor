#pragma once
// Blackjack, "21" (batch 3d): the dealer on the left before the theme's wall, the felt with the two hands, the score,
// one pip per hand and the buttons on the right, the dealer's speech bubble. Plain LVGL objects; the felt and wall
// patterns from boxes and tiled images, the dealer a picture expanded from the asset pack's paletted sprite.
#include <cstdint>

#include "lvgl.h"
#include "../../model/views.h"
#include "../theme/theme_def.h"

namespace ui::screens {

// The dealer's pose as the asset pack has it: w x h palette indices, each a sx x sy block; keyed: index 0 is clear.
struct BlackjackArt {
  const uint16_t *pal = nullptr;  // nullptr: no picture
  const uint8_t *idx = nullptr;
  uint16_t w = 0, h = 0;
  uint8_t sx = 1, sy = 1;
  bool keyed = false;
  int id = -1;  // the pose it is: expanded again only when this changes
};

// Where a tap lands (the glue routes it): the dealer, a button, or nothing.
enum class BlackjackSpot : uint8_t { None, Dealer, Main, Hit, Stand };
BlackjackSpot blackjackSpot(int x, int y, bool one_button);

struct BlackjackScreen;
BlackjackScreen *blackjackCreate(lv_obj_t *parent, const theme::ThemeDef &t);
void blackjackUpdate(BlackjackScreen *s, const model::BlackjackView &v, const BlackjackArt &art);
void blackjackDelete(BlackjackScreen *s);

}  // namespace ui::screens
