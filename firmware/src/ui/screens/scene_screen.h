#pragma once
// The ambient scenes (batch 3b): the scene's own pixels on a pixel surface the board rasterises (fx/pixel_surface),
// the corner text and the theme's frame. One screen for all eight scenes. Internal to ui/screens.
#include <cstdint>

#include "lvgl.h"
#include "../../model/views.h"
#include "../theme/theme_def.h"
#include "../fx/pixel_surface.h"

namespace ui::screens {

// Who draws the scene's pixels: called in LVGL's draw for the area being redrawn (the whole page after each frame).
struct SceneArt {
  fx::Raster raster = nullptr;
  void *ctx = nullptr;
};

struct SceneScreen;
SceneScreen *sceneCreate(lv_obj_t *parent, const theme::ThemeDef &t, const SceneArt &art);
// Redraws the surface (the scene moved) and updates the corner text and frame.
void sceneUpdate(SceneScreen *s, const model::SceneView &v);
void sceneDelete(SceneScreen *s);

}  // namespace ui::screens
