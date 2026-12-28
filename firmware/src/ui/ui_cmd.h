#pragma once

// The UI command queue (architecture/gui-lvgl/02-target-architecture.md 4.4). Other tasks (the HTTP server) never touch
// LVGL, the model or the state the UI task owns: they post a Cmd and, where they need an answer, wait a bounded time
// on a Handoff. The UI task takes the commands at the top of its loop and runs them there. std headers only, so core/
// and main/ can use it without LVGL; the queue itself is FreeRTOS (ui_cmd.cpp).

#include <atomic>
#include <cstdint>
#include <string>

namespace ui::cmd {

// One hand-off of a buffer (a reply slot, a snapshot buffer, an image buffer) between a requester and the UI task.
// State and generation are one atomic word, so every step is a single compare-and-swap:
//   requester: claim()  Free/Done/Cancelled -> Pending (new generation)
//   UI task:   begin()  Pending -> Copying    (only for the generation of the command it holds)
//              finish() Copying -> Done
//   requester: cancel() Pending -> Cancelled  after its wait ran out
// When cancel() succeeds the UI task will never touch the buffer, and the requester may reuse it at once. When it fails
// the UI task is copying (or just finished): the requester waits for Done before it answers or reuses the buffer. The
// copy is bounded and never blocks, so that wait is short. A late command (its generation is no longer Pending) is
// dropped by begin(), so a stale reply never overwrites a newer one.
class Handoff {
 public:
  enum State : uint32_t { Free = 0, Pending = 1, Copying = 2, Done = 3, Cancelled = 4 };

  bool claim(uint32_t &gen)
  {
    uint32_t w = word_.load(std::memory_order_acquire);
    State s = stateOf(w);
    if (s == Pending || s == Copying) return false;
    uint32_t g = (genOf(w) + 1) & GEN_MASK;
    if (!word_.compare_exchange_strong(w, pack(g, Pending), std::memory_order_acq_rel)) return false;
    gen = g;
    return true;
  }
  bool begin(uint32_t gen)
  {
    uint32_t w = pack(gen, Pending);
    return word_.compare_exchange_strong(w, pack(gen, Copying), std::memory_order_acq_rel);
  }
  void finish(uint32_t gen) { word_.store(pack(gen, Done), std::memory_order_release); }
  bool cancel(uint32_t gen)
  {
    uint32_t w = pack(gen, Pending);
    return word_.compare_exchange_strong(w, pack(gen, Cancelled), std::memory_order_acq_rel);
  }
  bool done(uint32_t gen) const { return word_.load(std::memory_order_acquire) == pack(gen, Done); }
  State state() const { return stateOf(word_.load(std::memory_order_acquire)); }

 private:
  static constexpr uint32_t GEN_MASK = 0xFFFFFF;
  static constexpr uint32_t pack(uint32_t gen, State s) { return (gen & GEN_MASK) << 8 | s; }
  static constexpr State stateOf(uint32_t w) { return (State)(w & 0xFF); }
  static constexpr uint32_t genOf(uint32_t w) { return w >> 8; }
  std::atomic<uint32_t> word_{ 0 };
};

enum class Kind : uint8_t {
  Command,         // POST /cmd: payload Strings{name, arg}; reply text
  Page,            // POST /page: a = page (enum Mode)
  Home,            // POST /clock
  Text,            // POST /text: payload Strings{text, title}, a = ttl s
  Image,           // POST /image: payload = the image buffer handed over, a = ttl s; reply back = the one it replaced
  Snapshot,        // GET /screen: payload = the requester's buffer; reply value 1 = copied, 0 = no frame yet
  Brightness,      // /brightness: a = new level or -1; reply value = level (-1 = no backlight)
  Display,         // /display: a = 0/1 or -1; reply value = on (-1 = no control)
  Beep,            // POST /beep: a = volume or -1, b = Hz, c = ms; reply value = volume (-1 = no speaker)
  SettingsText,    // GET /api/settings: reply text
  ApplySettings,   // POST /api/settings: payload Strings{body}; reply value 1 = applied, text = error
  ReleaseAssets,   // before POST /assets unmaps the pack: drop every reference into it
  RestoreAssets,   // the pack was not replaced: map it again
  Redraw,          // the page again (an upload that failed)
};

// Text payloads: allocated by the sender, freed by the UI task whatever happens to the command.
struct Strings {
  std::string a, b;
};

struct Cmd {
  Kind kind;
  int32_t a, b, c;
  void *payload;  // owned as the kind says
  uint32_t gen;   // the requester's Handoff generation (0 = no reply wanted)
};

constexpr int DEPTH = 16;

bool post(const Cmd &c);  // any task; false when the queue is full (the request answers 503)
bool take(Cmd &c);        // the UI task; never waits

}  // namespace ui::cmd
