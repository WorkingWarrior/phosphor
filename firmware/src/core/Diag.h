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

// Main loop task.
void loopWake();                                // once per loop pass
void frameRendered(int page, uint32_t us);     // one render pass of the board (push included)
void framePushed(uint32_t us);                  // one frame sent to the panel (rotate + DMA)
void flushTimeout();                            // a DMA chunk did not report done in time

// Radio task: armed while a stream is playing, so the silence between streams does not count as underruns.
void radioArm(bool playing);
void radioRingFill(uint32_t bytes);  // bytes waiting in the network ring while playing
void radioDry();                     // the ring ran dry while playing, prebuffering again
// I2S interrupt (on_send_q_ovf): the DMA queue had nothing new to send.
void radioUnderrunFromIsr();

// The JSON body of GET /diag. Rates (wake-ups/s, fps, CPU shares) cover the time since the previous call, or since
// boot on the first one. page_names[i] names page i of frameRendered.
std::string json(const char *const *page_names, int pages);

}  // namespace diag
