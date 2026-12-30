#pragma once
// The pages' pictures under the native screens (from Gadget.cpp and the games, GUI refactor stage 4): the machine
// themes' clock world, the radio's backdrop and companion and its equalizer's motion, the weather sky, the timer's
// rocket, the ambient scenes' pixels and the games' screens. Their inputs are model::pages' and model::apps'. Also the
// geometry and the scene calls model::Host needs from the UI (the composition root installs them). LVGL's task only.
#include <cstdint>

#include "../../model/ui_model.h"
#include "../../model/views.h"
#include "radio_screen.h"
#include "scene_screen.h"
#include "weather_screen.h"

namespace model {
struct Time;
}

namespace ui::screens {

// The clock's picture: the machine themes' moving world, nullptr for the theme's surface (the VFD, the C64).
const uint16_t *clockArt();
uint32_t clockFrameMs();  // the clock's redraw period the theme asks for, 0 = the page's default
// One step of the radio's equalizer (levels and falling peaks, the needles) into v, from model::pages::radioEq.
void radioStep(model::RadioView &v);
void radioArt(bool fresh, RadioArt &art);  // fresh: the canvas may hold another page
void weatherArt(bool fresh, WeatherArt &art);
// The timer's picture: the theme's machine and the rocket, redrawn only when it can have changed (fresh, a theme
// switch, the launch running).
const uint16_t *timerArt(bool fresh, bool &changed);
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
