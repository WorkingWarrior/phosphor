#pragma once
// Sends a landscape RGB565 frame to the native portrait panel through two internal DMA chunks, with explicit
// ownership of each chunk (fixes F-07, architecture/gui-lvgl/01-audit.md; contract in 02-target-architecture.md 4.1).
//
// Pure C++ (no ESP-IDF): the panel is reached through PanelPort, so the ownership rules are host-tested against a
// fake panel that completes early, late or never (firmware/test/frame_pusher_host_test.cpp).
//
// Ownership. Transfers complete in the order they were queued (one SPI device, one queue). Each queued chunk gets
// the next sequence number; the flush-done interrupt counts completions (done_). A chunk belongs to the driver from
// the moment it is numbered until done_ reaches its number, and only then may the CPU write into it again.
// The number is assigned *before* PanelPort::queue is called, because the completion interrupt may run before
// queue() returns (esp_lcd queues the transaction, and a short transfer can finish while the caller is preempted).
// If queue() reports that nothing was queued, the number is taken back: no completion will come for it.
//
// Timeouts never return ownership. When a chunk is not confirmed in time, the frame stops, and all outstanding
// transfers get a second, longer bound. Confirmed: Failed, both chunks free. Still not confirmed: the port is asked
// to recover (tear down and rebuild the panel IO, which ends every transfer); only a successful recovery frees the
// chunks (Failed). A failed recovery is Faulted, for good: no chunk is touched again and push() returns Faulted
// at once. A completion count above the queued count (an interrupt for nothing queued) breaks the bookkeeping and is
// handled like a lost completion.
#include <atomic>
#include <cstdint>

namespace hal::display {

enum class PushResult : uint8_t {
  Ok,       // every chunk confirmed done: both chunks are free
  Failed,   // a chunk was not queued or not confirmed in time; recovered, both chunks are free; the frame is incomplete
  Faulted,  // recovery failed: the display is stopped, no chunk may be touched; the caller escalates (restart)
};

// The panel side, implemented over esp_lcd on the device and by fakes in the host tests.
struct PanelPort {
  // Starts sending rows [row0, row0 + rows) of the native panel from chunk. True when the transfer was queued: one
  // completion will follow (FramePusher::onDoneFromIsr), possibly before this returns. False when nothing was
  // queued: no completion will follow, and the chunk was not handed to DMA.
  virtual bool queue(const uint16_t *chunk, int row0, int rows) = 0;
  // Sleeps until a completion may have arrived or ms pass. Spurious and stale wake-ups are fine.
  virtual void wait(uint32_t ms) = 0;
  virtual uint32_t nowMs() = 0;
  // Ends every outstanding transfer and makes the panel usable again; true on success. After true no completion of
  // an earlier transfer may arrive.
  virtual bool recover() = 0;

 protected:
  ~PanelPort() = default;
};

class FramePusher {
 public:
  static constexpr int W = 640, H = 172;      // landscape
  static constexpr int NATIVE_W = H;          // the native panel is portrait: 172 wide, 640 tall
  static constexpr int CHUNK_ROWS = 32;       // native rows per chunk
  static constexpr int CHUNK_PIXELS = NATIVE_W * CHUNK_ROWS;
  static constexpr uint32_t CHUNK_TIMEOUT_MS = 500;   // one 11 KB chunk takes about 2 ms at 40 MHz quad
  static constexpr uint32_t DRAIN_TIMEOUT_MS = 1000;  // the second bound, after a timeout

  // chunk0/chunk1: CHUNK_PIXELS each, DMA-capable internal RAM. swap: send the high byte of each pixel first.
  FramePusher(PanelPort &port, uint16_t *chunk0, uint16_t *chunk1, bool swap)
    : port_(port), chunk_{ chunk0, chunk1 }, swap_(swap)
  {
  }

  // Rotates the landscape frame into the native panel and sends it from native row 0. Blocking; one task only. The
  // source is only read, never handed to DMA.
  PushResult push(const uint16_t *landscape)
  {
    if (faulted_) return PushResult::Faulted;
    if (ahead()) return lost();
    bool failed = false;
    for (int x0 = 0, n = 0; x0 < W; x0 += CHUNK_ROWS, n++) {
      int c = n & 1;
      if (!doneUpTo(seq_[c], CHUNK_TIMEOUT_MS)) return lost();
      rotate(landscape, x0, chunk_[c]);
      uint32_t before = seq_[c];
      seq_[c] = ++queued_;  // the driver's from here on: its completion may come before queue() returns
      if (!port_.queue(chunk_[c], x0, CHUNK_ROWS)) {
        queued_--;  // nothing queued, no completion will come
        seq_[c] = before;
        failed = true;
        break;
      }
    }
    if (!doneUpTo(queued_, CHUNK_TIMEOUT_MS)) return lost();
    if (ahead()) return lost();
    return failed ? PushResult::Failed : PushResult::Ok;
  }

  // The flush-done interrupt: one transfer finished.
  void onDoneFromIsr() { done_.fetch_add(1, std::memory_order_release); }

  bool faulted() const { return faulted_; }
  // Counters for /diag.
  uint32_t timeouts() const { return timeouts_; }
  uint32_t recoveries() const { return recoveries_; }

  // Where landscape (x, y) lands in a chunk that starts at landscape column x0 (native row x0). Public for the tests.
  static int nativeIndex(int x, int y, int x0) { return (x - x0) * NATIVE_W + (NATIVE_W - 1 - y); }

 private:
  // Landscape (x, y) maps to native (NATIVE_W - 1 - y, x): the long edge of the bar runs down the native panel.
  // Reads the source row by row (sequential in PSRAM) and scatters into the small internal chunk.
  void rotate(const uint16_t *landscape, int x0, uint16_t *buf) const
  {
    for (int y = 0; y < H; y++) {
      const uint16_t *src = landscape + y * W + x0;
      uint16_t *dst = buf + (NATIVE_W - 1 - y);
      for (int i = 0; i < CHUNK_ROWS; i++) {
        uint16_t px = src[i];
        dst[i * NATIVE_W] = swap_ ? (uint16_t)((px << 8) | (px >> 8)) : px;
      }
    }
  }

  // Waits until the completion count reaches seq (wrap-safe), for at most ms.
  bool doneUpTo(uint32_t seq, uint32_t ms)
  {
    uint32_t start = port_.nowMs();
    for (;;) {
      if ((int32_t)(done_.load(std::memory_order_acquire) - seq) >= 0) return true;
      uint32_t spent = port_.nowMs() - start;
      if (spent >= ms) return false;
      port_.wait(ms - spent);
    }
  }

  // More completions than transfers queued.
  bool ahead() const { return (int32_t)(done_.load(std::memory_order_acquire) - queued_) > 0; }

  // A chunk not confirmed in time, or a completion for nothing: no chunk is touched until this is settled.
  PushResult lost()
  {
    timeouts_++;
    if (!ahead() && doneUpTo(queued_, DRAIN_TIMEOUT_MS) && !ahead()) return PushResult::Failed;
    if (port_.recover()) {
      recoveries_++;
      done_.store(queued_, std::memory_order_release);  // nothing is outstanding after a recovery
      seq_[0] = seq_[1] = queued_;
      return PushResult::Failed;
    }
    faulted_ = true;
    return PushResult::Faulted;
  }

  PanelPort &port_;
  uint16_t *chunk_[2];
  bool swap_;
  std::atomic<uint32_t> done_{ 0 };  // completions, counted by the interrupt
  uint32_t queued_ = 0;              // transfers queued (this task only)
  uint32_t seq_[2] = { 0, 0 };       // the number of each chunk's last transfer; free once done_ reaches it
  bool faulted_ = false;
  uint32_t timeouts_ = 0, recoveries_ = 0;
};

}  // namespace hal::display
