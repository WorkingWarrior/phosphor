#pragma once
// The volume overlay over a native screen while the volume changes (the radio shows it in its title line instead): a box
// across the middle with the label and 20 bars, lit up to the volume. On LVGL's top layer. LVGL's task only.
#include "../theme/theme_def.h"

namespace ui::components {

void volumeShow(const theme::ThemeDef &t, int volume, const char *label);  // volume 0..100
void volumeHide();

}  // namespace ui::components
