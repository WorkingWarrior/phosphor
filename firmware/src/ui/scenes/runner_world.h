#pragma once

// The endless runner's world as a picture: the scenery of its zone (four per theme), the obstacles and the runner, drawn
// into the pixel surface (surface.h) in the theme's look (look.h). Everything over it (score, panels, the C64 frame) is
// the screen's (ui/screens/runner_screen). The world comes from model/views' runnerWorld.

#include <stdint.h>
#include "../../model/views.h"

namespace scenes {

int runnerScale();  // pixels per world cell: 4, the C64 theme 5
void runnerWorldDraw(const model::RunnerWorld &w);
// Something in sight moves by the clock (falling snow, flapping flyers), so the picture changes while the game stands.
bool runnerWorldAnimated(const model::RunnerWorld &w);

}  // namespace scenes
