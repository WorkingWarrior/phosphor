#pragma once
// The screen power transition of an old CRT: the picture squeezes into a hot line that shrinks to a dot (collapse), or
// the reverse (unfold). Pure pixels, no LVGL and no waiting: the owner draws frame i when it is due (every FRAME_MS)
// and pushes it, so the loop keeps running between frames (03-migration-roadmap.md stage 4).

#include <stdint.h>

namespace ui::fx::crt {

enum class Kind : uint8_t { Collapse, Unfold };

constexpr int SQUEEZE_FRAMES = 6;
constexpr int SHRINK_FRAMES = 4;
constexpr int FRAMES = SQUEEZE_FRAMES + SHRINK_FRAMES;  // both kinds
constexpr uint32_t FRAME_MS = 21;  // the pace the squeeze was timed with
// Unfold: the light comes up with this frame (after the first, the dot), over LIGHT_MS.
constexpr int UNFOLD_LIGHT_FRAME = 1;
constexpr uint32_t UNFOLD_LIGHT_MS = 60;

// Frame i (0..FRAMES-1) of the transition into dst (w x h RGB565). picture: the page that collapses or unfolds, w x h,
// left unchanged; it must not change during the transition (the owner keeps its own copy).
void draw(Kind kind, int i, const uint16_t *picture, uint16_t *dst, int w, int h, uint16_t bg, uint16_t ink);

}  // namespace ui::fx::crt
