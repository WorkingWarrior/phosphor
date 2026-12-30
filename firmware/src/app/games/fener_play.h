#pragma once

// Fener Bekcisi as played on the device: the one game (app/games/fener), its stored hi-scores and click switch (NVS
// namespace "play": fener_hiA, fener_hiB, fener_tick) and its tones on the speaker. The view is model/views'
// fenerView, the screen ui/screens/fener_screen. Runs in the UI task.

#include <cstdint>
#include "fener.h"

namespace app::games::fener_play {

const Fener &game();
void enter();  // loads the stored values, shows the title
void exit();   // closes the NVS handle
bool touchDown(int y);  // true = the touch was used (see Fener::touchDown)
bool gesture(Fener::Input in, int x, int y);  // true = used; saves what changed, plays the tones
bool tick();   // true = the picture changed; saves what changed, plays the tones
int64_t nowMs();  // the game's clock (monotonic ms)

}  // namespace app::games::fener_play
