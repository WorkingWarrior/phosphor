#pragma once
// Runtime counters for GET /diag (GUI refactor stage 0, architecture/gui-lvgl/03-migration-roadmap.md): a
// baseline to compare each later stage against, and a permanent way to look at a device in the field.
//
// Every counter is a std::atomic, written with relaxed order: each one stands alone (no value is published through
// another), so no ordering between them is needed, and a reader may see one counter a little older than the next.
// The writers are the main loop, the radio task and the I2S interrupt; /diag reads them from the HTTP task.
#include <cstdint>
#include <string>

namespace diag {

// Main loop task. Frame time is split into three spans that never overlap, so no cost is counted twice:
//   render   producing the picture's content outside LVGL (the legacy canvas drawing, scene simulations)
//   compose  an LVGL refresh: drawing the objects into the frame buffer, push excluded
//   transfer one frame sent to the panel (rotate + DMA)
// renderBegin() starts a render pass; compose and transfer spans that run inside it (present() refreshes and pushes
// synchronously) are subtracted from it by frameRendered().
void loopWake();                                // once per loop pass
void renderBegin();
void frameRendered(int page, uint32_t us);     // the whole render pass; recorded without the nested spans
void frameComposed(uint32_t us);                // one LVGL refresh, transfer excluded
void framePushed(uint32_t us);                  // one frame sent to the panel (rotate + DMA)
void flushTimeout(uint32_t us);                 // a frame did not reach the panel whole; us: the attempt (transfer)

// Radio task: armed while a stream is playing, so the silence between streams does not count as underruns.
void radioArm(bool playing);
void radioRingFill(uint32_t bytes);  // bytes waiting in the network ring while playing
void radioDry();                     // the ring ran dry while playing, prebuffering again
// I2S interrupt (on_send_q_ovf): the DMA queue had nothing new to send.
void radioUnderrunFromIsr();

// Where /diag reads the UI's heap use from (LVGL's own allocations, PSRAM): bytes now, the most since boot, blocks.
// Any task.
struct UiHeap { uint32_t used, peak, blocks; };
void setUiHeapSource(UiHeap (*source)());

// The JSON body of GET /diag. Rates (wake-ups/s, fps, CPU shares) cover the time since the previous call, or since
// boot on the first one. page_names[i] names page i of frameRendered.
std::string json(const char *const *page_names, int pages);

}  // namespace diag
