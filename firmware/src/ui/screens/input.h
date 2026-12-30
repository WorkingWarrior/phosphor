#pragma once
// The screen's press, move and release (ui/runtime Hooks) as the pages' gestures (from Touch349Board, GUI refactor
// stage 5): horizontal swipe, vertical swipe, long press (fires while held), tap. The classification is the pure
// gesture::Tracker (ui/runtime/gesture.h, host-tested); this delivers its results to model::pages and model::apps.
// UI task only.
#include <cstdint>
#include <string>

namespace ui::screens {

void touchDown(int x, int y, int64_t ms);
void touchMove(int x, int y, int64_t ms);
void touchUp();

// /cmd touch: "tap,x,y" (also hold, left, right, up, down, and the bare finger edges press and release) in screen
// pixels: a gesture without a finger (screenshots, tests). It goes through LVGL's input like a finger, on the loop's
// next pass. Answers JSON.
std::string injectTouch(const std::string &arg);

}  // namespace ui::screens
