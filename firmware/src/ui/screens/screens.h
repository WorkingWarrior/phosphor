#pragma once
// The native screens (architecture/gui-lvgl/02-target-architecture.md 4.8): one at a time in the runtime's native layer,
// built for the current theme from the model's views. LVGL's task only; nothing here when the runtime is Degraded.
#include <cstdint>

#include "../../model/views.h"
#include "../theme/theme_def.h"

namespace ui::screens {

enum class Kind : uint8_t { None, Clock };

// The theme switch (02 5.5): the screen and the overlays go, the styles are rebuilt, the next show builds anew.
void setTheme(theme::Id id);
// Shows the clock (building it when another or no screen is up) and updates it; art: a 640x172 RGB565 picture to
// show behind it (the machine themes' scenes), nullptr for the theme's surface. False in Degraded.
bool clock(const model::ClockView &v, const uint16_t *art);
// Deletes the native screen (a bridge page is up).
void leave();
Kind current();

}  // namespace ui::screens
