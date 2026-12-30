#pragma once
// The VFD weather page's sky, one 100x34 dot matrix (4 px pitch) right of the readings (drawn by ui/fx/dot_matrix): the
// weather itself fills it, a striped synthwave sun, a crescent with stars, drifting clouds in two layers, rain, snow,
// fog bands, lightning. Colors from the scenes' look (look.h).
#include <stdint.h>
#include "../../model/views.h"

namespace scenes {

constexpr int SKY_COLS = 100, SKY_ROWS = 34;

// Fills cells (RGB565, 0 = unlit) with sky s by day or night at animation time t_ms (wraps like a 32-bit ms counter).
void skyCells(uint16_t (*cells)[SKY_COLS], model::Sky s, bool day, uint32_t t_ms);

}  // namespace scenes
