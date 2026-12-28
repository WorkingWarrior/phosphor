#pragma once

// The system pages (batch 3e; 01 D-1 option A: the theme's own dot faces, no second font family): device information,
// a text message fitted at the largest pitch that fits, a short notice, the Wi-Fi setup steps with a QR code
// (lv_qrcode), and a pushed picture. Pages built once from their view; the information page updates its values, the
// others are made anew when their texts change (systemShows says whether the screen up shows the view).

#include <cstdint>

#include "lvgl.h"
#include "../../model/views.h"
#include "../theme/theme_def.h"

namespace ui::screens {

enum class SystemKind : uint8_t { Info, Message, Notice, Setup, Image };

struct SystemScreen;
SystemScreen *infoCreate(lv_obj_t *parent, const theme::ThemeDef &t);
void infoUpdate(SystemScreen *s, const model::InfoView &v);
SystemScreen *messageCreate(lv_obj_t *parent, const theme::ThemeDef &t, const model::MessageView &v);
void messageUpdate(SystemScreen *s, const model::MessageView &v);  // the header's status only
SystemScreen *noticeCreate(lv_obj_t *parent, const theme::ThemeDef &t, const model::NoticeView &v);
SystemScreen *setupCreate(lv_obj_t *parent, const theme::ThemeDef &t, const model::SetupView &v);
// A 640x172 RGB565 picture (POST /image): redrawn on every update (its pixels change only before a render).
SystemScreen *imageCreate(lv_obj_t *parent);
void imageUpdate(SystemScreen *s, const uint16_t *px);

SystemKind systemKind(const SystemScreen *s);
bool systemShows(const SystemScreen *s, const model::MessageView &v);
bool systemShows(const SystemScreen *s, const model::NoticeView &v);
bool systemShows(const SystemScreen *s, const model::SetupView &v);
void systemDelete(SystemScreen *s);

}  // namespace ui::screens
