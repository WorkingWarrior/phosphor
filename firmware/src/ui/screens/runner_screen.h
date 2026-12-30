#pragma once

// The endless runner (batch 3d): the world on a pixel surface the game rasterises (02-target-architecture.md 6.2:
// sprites and parallax scenery scroll every frame), and over it as LVGL objects the score, the best score, the zone
// banner, the title and game-over panels and the theme's frame.

#include "lvgl.h"
#include "../../model/views.h"
#include "../theme/theme_def.h"
#include "../fx/pixel_surface.h"

namespace ui::screens {

struct RunnerArt {
  fx::Raster raster = nullptr;
  void *ctx = nullptr;
};

struct RunnerScreen;
RunnerScreen *runnerCreate(lv_obj_t *parent, const theme::ThemeDef &t, const RunnerArt &art);
void runnerUpdate(RunnerScreen *s, const model::RunnerView &v);
void runnerDelete(RunnerScreen *s);

}  // namespace ui::screens
