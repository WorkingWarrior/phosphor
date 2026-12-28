#pragma once
// The egg timer (batch 3a): big digits, title, set time and state, progress bar and the five step buttons. Internal to
// ui/screens.
#include "lvgl.h"
#include "../../model/views.h"
#include "../theme/theme_def.h"

namespace ui::screens {

struct TimerScreen;
TimerScreen *timerCreate(lv_obj_t *parent, const theme::ThemeDef &t);
// art: the legacy picture and rocket (nullptr: none); art_changed: its pixels changed since the last call.
void timerUpdate(TimerScreen *s, const model::TimerView &v, const uint16_t *art, bool art_changed);
void timerDelete(TimerScreen *s);

}  // namespace ui::screens
