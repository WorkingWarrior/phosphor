#pragma once

// The settings page (batch 3e): the item list on the left with the selected row marked, a scroll mark on the divider,
// and on the right either the selected item's value between two tap arrows or a few lines (help, Wi-Fi, about) with an
// optional QR code (lv_qrcode). The list is updated in place; the right panel is built anew when its content changes
// (taps only). The tap geometry is model::settings_menu's, from settingsLayout().

#include "lvgl.h"
#include "../../model/views.h"
#include "../theme/theme_def.h"

namespace ui::screens {

struct SettingsScreen;
SettingsScreen *settingsCreate(lv_obj_t *parent, const theme::ThemeDef &t);
void settingsUpdate(SettingsScreen *s, const model::SettingsView &v);
void settingsDelete(SettingsScreen *s);

// The layout the touch rules need (model::settings_menu::Layout, field for field).
struct SettingsGeometry {
  int list_right, row_y, row_h, panel_mid, zone_l, zone_r;
};
SettingsGeometry settingsLayout();

}  // namespace ui::screens
