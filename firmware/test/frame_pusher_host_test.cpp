// Host test of hal/frame_pusher.h: DMA chunk ownership against a fake panel whose transfers complete before queue()
// returns, late, too late, or never, or fail to queue. A chunk the CPU writes while "DMA" still reads it, a frame
// that comes out wrong, or a buffer touched after a fault fails the test.
//
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src
//       -o /tmp/frame_pusher firmware/test/frame_pusher_host_test.cpp && /tmp/frame_pusher
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <vector>

#include "hal/frame_pusher.h"

using hal::display::FramePusher;
using hal::display::PushResult;

static int failures = 0;
#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      std::printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                      \
    }                                                                  \
  } while (0)

constexpr int NW = FramePusher::NATIVE_W, NH = FramePusher::W, CP = FramePusher::CHUNK_PIXELS;
constexpr uint32_t NEVER = 0xffffffffu;

// What the fake does with the transfer queued as number n (counted from 0 over the whole test).
struct Plan {
  bool fail_queue = false;  // queue() returns false, nothing is sent
  bool in_queue = false;    // completes inside queue(), before it returns
  uint32_t after_ms = 2;    // otherwise completes this long after queueing; NEVER = lost
};

struct FakePanel : hal::display::PanelPort {
  struct Transfer {
    const uint16_t *buf;
    std::vector<uint16_t> copy;  // the chunk as handed over: "DMA" reads it until completion
    int row0;
    uint32_t due;
  };
  FramePusher *pusher = nullptr;
  uint32_t now = 0;
  std::deque<Transfer> flight;  // completes in order
  std::vector<uint16_t> native = std::vector<uint16_t>(NW * NH, 0);  // what the panel shows
  std::vector<Plan> plans;
  size_t queued_total = 0;
  int queue_calls = 0, recover_calls = 0;
  bool recover_ok = true;
  int violations = 0;

  Plan plan(size_t n) const { return n < plans.size() ? plans[n] : Plan{}; }

  bool queue(const uint16_t *chunk, int row0, int rows) override
  {
    queue_calls++;
    CHECK(rows == FramePusher::CHUNK_ROWS);
    for (auto &t : flight) {
      if (t.buf == chunk) violations++;  // handed over again while still in flight
    }
    Plan p = plan(queued_total++);
    if (p.fail_queue) return false;
    flight.push_back({ chunk, std::vector<uint16_t>(chunk, chunk + CP), row0, p.after_ms == NEVER ? NEVER : now + p.after_ms });
    if (p.in_queue) {
      flight.back().due = now;
      deliver();  // the interrupt runs before queue() returns
    }
    return true;
  }

  // Completes due transfers in order; a lost one blocks those behind it (one SPI queue).
  void deliver()
  {
    while (!flight.empty() && flight.front().due != NEVER && flight.front().due <= now) {
      Transfer &t = flight.front();
      if (std::memcmp(t.buf, t.copy.data(), CP * 2) != 0) violations++;  // written while DMA read it
      std::memcpy(&native[t.row0 * NW], t.copy.data(), CP * 2);
      flight.pop_front();
      pusher->onDoneFromIsr();
    }
  }

  void wait(uint32_t ms) override
  {
    uint32_t until = now + ms;
    if (!flight.empty() && flight.front().due != NEVER && flight.front().due < until) until = flight.front().due;
    now = until > now ? until : now + 1;
    deliver();
  }

  uint32_t nowMs() override { return now; }

  bool recover() override
  {
    recover_calls++;
    if (!recover_ok) return false;
    flight.clear();  // the IO is rebuilt: every transfer has ended, no completion follows
    return true;
  }
};

struct Rig {
  std::vector<uint16_t> c0 = std::vector<uint16_t>(CP), c1 = std::vector<uint16_t>(CP);
  FakePanel panel;
  FramePusher pusher{ panel, c0.data(), c1.data(), true };
  std::vector<uint16_t> frame = std::vector<uint16_t>(FramePusher::W * FramePusher::H);
  Rig(uint16_t seed = 1)
  {
    panel.pusher = &pusher;
    fill(seed);
  }
  void fill(uint16_t seed)
  {
    for (int i = 0; i < (int)frame.size(); i++) frame[i] = (uint16_t)(i * 2654435761u >> 7) ^ seed;
  }
  // The panel shows the frame: landscape (x, y) at native (NW - 1 - y, x), high byte first.
  bool shown() const
  {
    for (int y = 0; y < FramePusher::H; y++) {
      for (int x = 0; x < FramePusher::W; x++) {
        uint16_t px = frame[y * FramePusher::W + x];
        if (panel.native[x * NW + (NW - 1 - y)] != (uint16_t)((px << 8) | (px >> 8))) return false;
      }
    }
    return true;
  }
};

constexpr int CHUNKS = FramePusher::W / FramePusher::CHUNK_ROWS;

static void completes_before_queue_returns()
{
  Rig r;
  for (int i = 0; i < 3 * CHUNKS; i++) r.panel.plans.push_back(Plan{ false, true, 0 });
  for (int f = 0; f < 3; f++) {
    r.fill((uint16_t)(f + 7));
    CHECK(r.pusher.push(r.frame.data()) == PushResult::Ok);
    CHECK(r.shown());
  }
  CHECK(r.panel.violations == 0);
  CHECK(r.panel.flight.empty());
}

static void completes_late_within_bound()
{
  Rig r;
  for (int i = 0; i < CHUNKS; i++) r.panel.plans.push_back(Plan{ false, false, (uint32_t)(i % 3 == 0 ? 400 : 3) });
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Ok);
  CHECK(r.shown());
  CHECK(r.panel.violations == 0);
  CHECK(r.pusher.timeouts() == 0);
}

static void mixed_early_and_late()
{
  Rig r;
  for (int i = 0; i < 2 * CHUNKS; i++) r.panel.plans.push_back(Plan{ false, i % 2 == 0, (uint32_t)(i % 5) });
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Ok);
  r.fill(99);
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Ok);
  CHECK(r.shown());
  CHECK(r.panel.violations == 0);
}

static void completion_after_first_bound_is_waited_for()
{
  Rig r;
  r.panel.plans.resize(2 * CHUNKS);
  r.panel.plans[4].after_ms = 700;  // past 500 ms, inside the 1 s drain
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Failed);
  CHECK(r.panel.recover_calls == 0);
  CHECK(r.panel.flight.empty());
  CHECK(r.panel.violations == 0);
  CHECK(r.pusher.timeouts() == 1);
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Ok);  // both chunks free again
  CHECK(r.shown());
  CHECK(r.panel.violations == 0);
}

static void lost_completion_recovers()
{
  Rig r;
  r.panel.plans.resize(2 * CHUNKS);
  r.panel.plans[5].after_ms = NEVER;
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Failed);
  CHECK(r.panel.recover_calls == 1);
  CHECK(r.pusher.recoveries() == 1);
  CHECK(r.panel.violations == 0);  // the lost chunk was not written before the recovery
  r.fill(5);
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Ok);
  CHECK(r.shown());
  CHECK(r.panel.violations == 0);
}

static void lost_last_completion_recovers()
{
  Rig r;
  r.panel.plans.resize(2 * CHUNKS);
  r.panel.plans[CHUNKS - 1].after_ms = NEVER;
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Failed);
  CHECK(r.panel.recover_calls == 1);
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Ok);
  CHECK(r.panel.violations == 0);
}

static void failed_recovery_faults_for_good()
{
  Rig r;
  r.panel.plans.resize(CHUNKS);
  r.panel.plans[2].after_ms = NEVER;
  r.panel.recover_ok = false;
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Faulted);
  CHECK(r.pusher.faulted());
  std::vector<uint16_t> c0 = r.c0, c1 = r.c1;
  int calls = r.panel.queue_calls;
  r.fill(77);
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Faulted);
  CHECK(r.panel.queue_calls == calls);  // nothing queued
  CHECK(c0 == r.c0 && c1 == r.c1);      // no chunk touched
  CHECK(r.panel.violations == 0);
}

static void queue_error_is_failed_and_keeps_count()
{
  Rig r;
  r.panel.plans.resize(3 * CHUNKS);
  r.panel.plans[3].fail_queue = true;
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Failed);
  CHECK(r.panel.recover_calls == 0);
  CHECK(r.panel.flight.empty());
  CHECK(r.pusher.timeouts() == 0);
  // the next frame starts clean: the failed chunk took its number back
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Ok);
  CHECK(r.shown());
  CHECK(r.panel.violations == 0);
}

static void queue_error_on_first_chunk()
{
  Rig r;
  r.panel.plans.resize(2 * CHUNKS);
  r.panel.plans[0].fail_queue = true;
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Failed);
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Ok);
  CHECK(r.shown());
  CHECK(r.panel.violations == 0);
}

static void spurious_completion_is_handled_like_a_lost_one()
{
  Rig r;
  r.panel.plans.resize(2 * CHUNKS);
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Ok);
  r.pusher.onDoneFromIsr();  // an interrupt for nothing queued
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Failed);
  CHECK(r.panel.recover_calls == 1);
  CHECK(r.pusher.push(r.frame.data()) == PushResult::Ok);
  CHECK(r.panel.violations == 0);
}

static void rotation_without_swap()
{
  std::vector<uint16_t> c0(CP), c1(CP);
  FakePanel panel;
  FramePusher p(panel, c0.data(), c1.data(), false);
  panel.pusher = &p;
  std::vector<uint16_t> frame(FramePusher::W * FramePusher::H);
  for (int i = 0; i < (int)frame.size(); i++) frame[i] = (uint16_t)(i * 31 + 3);
  CHECK(p.push(frame.data()) == PushResult::Ok);
  bool ok = true;
  for (int y = 0; y < FramePusher::H; y++)
    for (int x = 0; x < FramePusher::W; x++) ok &= panel.native[x * NW + (NW - 1 - y)] == frame[y * FramePusher::W + x];
  CHECK(ok);
  CHECK(FramePusher::nativeIndex(33, 0, 32) == 1 * NW + NW - 1);
}

int main()
{
  completes_before_queue_returns();
  completes_late_within_bound();
  mixed_early_and_late();
  completion_after_first_bound_is_waited_for();
  lost_completion_recovers();
  lost_last_completion_recovers();
  failed_recovery_faults_for_good();
  queue_error_is_failed_and_keeps_count();
  queue_error_on_first_chunk();
  spurious_completion_is_handled_like_a_lost_one();
  rotation_without_swap();
  if (failures) {
    std::printf("frame_pusher: %d failure(s)\n", failures);
    return 1;
  }
  std::printf("frame_pusher: all checks passed\n");
  return 0;
}
