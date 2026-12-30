#include "runtime.h"

#include <cstring>

#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "../../hal/display.h"
#include "../fx/crt_transition.h"

namespace ui {

namespace {

namespace crt = fx::crt;

constexpr size_t FB_BYTES = (size_t)W * H * sizeof(uint16_t);
// The bar's palette from DESIGN.md (OKLCH converted), RGB565: the dark around the line and the line's glow.
constexpr uint16_t BG = 0x1081;
constexpr uint16_t INK = 0xF77C;

uint16_t *anim = nullptr;      // transition frames (PSRAM)
uint16_t *anim_src = nullptr;  // the picture that collapses: a copy, as the UI renders on meanwhile (PSRAM)
int crt_frame = -1;            // the next collapse frame, -1: none running
int64_t crt_next_ms = 0;       // when it is due

void push(crt::Kind kind, int i, const uint16_t *picture)
{
  crt::draw(kind, i, picture, anim, W, H, BG, INK);
  hal::display::push_frame(anim);  // Faulted: the loop restarts the board
}

}  // namespace

bool transitionsBegin()
{
  if (!anim) anim = (uint16_t *)heap_caps_malloc(FB_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return anim != nullptr;
}

bool collapseBegin(int64_t now_ms)
{
  const uint16_t *from = frame();  // what the panel shows
  if (from && anim && !anim_src) {
    anim_src = (uint16_t *)heap_caps_malloc(FB_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  }
  if (!from || !anim || !anim_src) return false;
  memcpy(anim_src, from, FB_BYTES);
  crt_frame = 0;
  crt_next_ms = now_ms;
  return true;
}

bool collapsePump(int64_t now_ms)
{
  if (crt_frame < 0 || now_ms < crt_next_ms) return false;
  push(crt::Kind::Collapse, crt_frame, anim_src);
  crt_next_ms = now_ms + crt::FRAME_MS;
  if (++crt_frame < crt::FRAMES) return false;
  crt_frame = -1;
  return true;
}

bool collapsing() { return crt_frame >= 0; }

int64_t collapseDue() { return crt_next_ms; }

void collapseStop() { crt_frame = -1; }

void unfold(const uint16_t *picture, void (*light)(uint32_t ms))
{
  if (!anim) {
    light(0);
    return;
  }
  for (int i = 0; i < crt::FRAMES; i++) {
    push(crt::Kind::Unfold, i, picture);
    if (i == crt::UNFOLD_LIGHT_FRAME) light(crt::UNFOLD_LIGHT_MS);
    vTaskDelay(pdMS_TO_TICKS(crt::FRAME_MS));
  }
}

}  // namespace ui
