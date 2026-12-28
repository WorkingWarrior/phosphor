#pragma once

// Fills the pixel scenes' host table (ui/scenes/host.h) from app/: motion, the speaker, the pomodoro durations, the
// weather, the holidays and the language. Called once from setup(), before the board draws anything.
void sceneHostInstall();
