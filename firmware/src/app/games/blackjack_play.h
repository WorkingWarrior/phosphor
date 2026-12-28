#pragma once

// Blackjack ("21") as played on the device: the one game (app/games/blackjack), its clock, the knock sensor and its
// tones on the speaker. The view is model/views' blackjackView, the screen ui/screens/blackjack_screen. Runs in the
// UI task.

#include <cstdint>
#include "blackjack.h"

namespace app::games::blackjack_play {

Blackjack &game();
int64_t nowMs();  // the game's clock (monotonic ms)
void enter();     // forgets old knocks, shows the start screen
void exit();
bool tick();      // a knock, then the game's own tick; true = the picture changed; plays the tones
void playTones();

}  // namespace app::games::blackjack_play
