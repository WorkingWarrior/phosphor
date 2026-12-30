#pragma once

// The endless runner as played on the device: the one game (app/games/runner), its clock, the stored best score (NVS
// namespace "games": run_hi2) and its tones on the speaker. The view is model/views' runnerView and runnerWorld, the
// world's picture ui/scenes/runner_world, the screen ui/screens/runner_screen. Runs in the UI task.

#include <cstdint>
#include "runner.h"

namespace app::games::runner_play {

const Runner &game();
int64_t nowMs();  // the game's clock (monotonic ms)
void enter(float view);  // view: world cells in sight; loads the best score, shows the title
void exit();             // closes the NVS handle
void touch(bool down, int y, int screen_h);  // finger edges (see Runner::touch)
bool gesture(Runner::Input in);  // true = used
bool tick(float view);   // true = the world moved; saves a new best, plays the tones

}  // namespace app::games::runner_play
