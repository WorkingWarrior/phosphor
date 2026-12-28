#pragma once
// Development gallery (CONFIG_PHOSPHOR_UI_GALLERY, 03 stage 2 item 7): every digit face, the text inks and the overlays
// in the current theme. Internal to ui/screens.
#include "lvgl.h"
#include "../theme/theme_def.h"

namespace ui::screens {

lv_obj_t *galleryCreate(lv_obj_t *parent, const theme::ThemeDef &t);

}  // namespace ui::screens
