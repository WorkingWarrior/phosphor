#pragma once
// The AXS15231B QSPI panel of the Waveshare ESP32-S3-Touch-LCD-3.49: bus, panel IO, init, board revision detection
// and whole-frame pushes with explicit DMA chunk ownership (frame_pusher.h). Main loop task only.
// Contract: architecture/gui-lvgl/02-target-architecture.md section 4.1.
#include <cstdint>

#include "esp_err.h"
#include "frame_pusher.h"

namespace hal::display {

constexpr int W = FramePusher::W, H = FramePusher::H;  // landscape, as the product sees it

struct Revision {
  bool v2 = false;   // PCB "Rev1.1": TE on GPIO21, backlight enable and touch IRQ through the expander
  int te_edges = 0;  // TE edges counted during detection (for /status)
};

// Bus, panel IO, panel init and revision detection (TE edges on GPIO21). On V1 also the panel reset on that pin.
esp_err_t begin(Revision &rev);
// Rotates and sends a whole landscape RGB565 frame from native row 0. Blocking. The source is only read.
PushResult push_frame(const uint16_t *landscape);
bool faulted();
// /diag
uint32_t timeouts();
uint32_t recoveries();

}  // namespace hal::display
