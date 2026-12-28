#pragma once
// The brightness overlay (architecture/gui-lvgl/02-target-architecture.md 6.1): over whatever is on screen, on LVGL's
// top layer, so neither the board nor a screen draws it. The picture sinks under the theme's surface (a trace stays),
// then one line across the middle: the label, a segment per brightness level (lit up to the level) and the level.
// Replaces the legacy overlay drawn into a copy of the picture (Touch349Board scratch_). LVGL's task only.
#include <cstdint>

namespace ui::components {

// Shows or updates the overlay: pct, the levels a step goes through (ascending), the label (translated by the caller).
void brightnessShow(int pct, const int *levels, int n, const char *label);
void brightnessHide();
bool brightnessShown();

}  // namespace ui::components
