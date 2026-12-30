#pragma once
// The tools of the Tools page (batch 3c): spirit level, coin, box breathing, scoreboard and lamp, one screen each, drawn
// from model::ToolView in the theme's colors, faces and digits. The rules are app/tools.h's; the board feeds the view.
// Internal to ui/screens.
#include "lvgl.h"
#include "../../model/views.h"
#include "../theme/theme_def.h"

namespace ui::screens {

// The scoreboard's reset key (the board's hit test shares it): top middle.
constexpr int SCORE_KEY_X = 262, SCORE_KEY_Y = 8, SCORE_KEY_W = 116, SCORE_KEY_H = 28;

struct ToolScreen;
ToolScreen *toolCreate(lv_obj_t *parent, const theme::ThemeDef &t, model::ToolView::Kind kind);
model::ToolView::Kind toolKind(const ToolScreen *s);
void toolUpdate(ToolScreen *s, const model::ToolView &v);
void toolDelete(ToolScreen *s);

}  // namespace ui::screens
