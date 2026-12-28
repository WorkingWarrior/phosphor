#pragma once
// The Degraded pages (ui::init failed: no LVGL, the runtime sends pictures to the panel as they are): plain text
// drawn straight into the board's 640x172 RGB565 picture, in the theme's palette and face, with its glow. The caller
// formats the texts. No LVGL objects.
#include <cstdint>

#include "../theme/theme_def.h"

namespace ui::screens {

// A title over a rule (none when title is empty), the text wrapped to fit below it, a hint at the bottom.
void degradedPage(uint16_t *cv, const theme::ThemeDef &t, const char *title, const char *text, const char *hint);
// The time large, the date under it.
void degradedClock(uint16_t *cv, const theme::ThemeDef &t, const char *time, const char *date);

}  // namespace ui::screens
