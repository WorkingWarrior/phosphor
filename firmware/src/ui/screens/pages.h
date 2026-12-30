#pragma once
// What the screens need from the pages beyond their views (from Gadget.cpp and the games, GUI refactor stage 4): the
// radio equalizer's motion, the ambient scenes' pixels, the games' screens; and the geometry and the scene calls
// model::Host needs from the UI (the composition root installs them). The machine themes' pictures are
// ui/scenes/page_art's. LVGL's task only.
#include <cstdint>

#include "../../model/ui_model.h"
#include "../../model/views.h"
#include "scene_screen.h"

namespace model {
struct Time;
}

namespace ui::screens {

// One step of the radio's equalizer (levels and falling peaks, the needles) into v, from model::pages::radioEq.
void radioStep(model::RadioView &v);
// The scene page: the corner text and frame (the frame itself is drawn in LVGL's draw, by sceneArt's raster).
void sceneView(const model::Time &now, model::SceneView &v);
SceneArt sceneArt();
uint32_t takeSceneUs();  // time spent in the scene's raster since the last call
// The open app's screen (a game; the tools show through tool()). False in Degraded or with no app.
bool app();

// For model::Host.
void sceneTap(model::Page page, int x, int y);
void sceneHold(model::Page page);
void sceneTick();
void snow(const char *what);
void settingsGeometry(int &list_right, int &row_y, int &row_h, int &panel_mid, int &zone_l, int &zone_r);
int menuTile(int tiles, int x);
bool scoreResetKey(int x, int y);
uint8_t blackjackSpotId(int x, int y, bool one_button);
int runnerScale();
bool runnerAnimated(const model::RunnerWorld &w);

}  // namespace ui::screens
