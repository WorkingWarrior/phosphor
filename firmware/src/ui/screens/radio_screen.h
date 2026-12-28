#pragma once
// The radio page (batch 3a): channel, genre, stereo and time on top, the station's name, what plays (or the volume while
// it changes), the tuning dial (the Amiga's tracker rows), the companion and the visualizer, the genre presets. Internal
// to ui/screens.
#include <cstdint>

#include "lvgl.h"
#include "../../model/views.h"
#include "../theme/theme_def.h"

namespace ui::screens {

// What the legacy code still makes for the page: the Amiga's backdrop picture (640 x 172 RGB565) and the companion's
// cells (26 x 32 RGB565 colors, 0 unlit, nullptr: no companion) with the colors that glow.
struct RadioArt {
  const uint16_t *picture = nullptr;
  bool picture_changed = false;
  const uint16_t *companion = nullptr;
  uint16_t unlit = 0, glow_key[2] = {}, glow[2] = {};
};

struct RadioScreen;
RadioScreen *radioCreate(lv_obj_t *parent, const theme::ThemeDef &t, const model::RadioView &v);
// False when the screen was built for another layout (the companion came or went): build it again.
bool radioFits(const RadioScreen *s, const model::RadioView &v);
void radioUpdate(RadioScreen *s, const model::RadioView &v, const RadioArt &art);
void radioDelete(RadioScreen *s);

}  // namespace ui::screens
