#pragma once
// The clock (batch 3a): big digits, the day, the alarm and the battery, laid out per theme. Internal to ui/screens.
#include "lvgl.h"
#include "../../model/views.h"
#include "../theme/theme_def.h"

namespace ui::screens {

struct ClockScreen;
ClockScreen *clockCreate(lv_obj_t *parent, const theme::ThemeDef &t);
void clockUpdate(ClockScreen *c, const model::ClockView &v, const uint16_t *art);
void clockDelete(ClockScreen *c);

}  // namespace ui::screens
