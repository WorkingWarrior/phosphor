// Host test for the cross-task snapshots (core/Snapshot.h) used by F-01..F-06: under real threads a reader never sees
// a struct mixed from two publications (MuxSnapshot), and a shared snapshot stays whole and alive for as long as a
// reader holds it while the writer keeps replacing it (SharedSnapshot). Run under ThreadSanitizer too: the payload is
// plain data, so any copy outside the lock would be reported as a race.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -pthread -I firmware/src -o /tmp/snapshot firmware/test/snapshot_host_test.cpp && /tmp/snapshot
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=thread -pthread -I firmware/src -o /tmp/snapshot_tsan firmware/test/snapshot_host_test.cpp && /tmp/snapshot_tsan

#include "core/Snapshot.h"
#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

static int fails = 0;
#define CHECK(cond, ...)                                   \
  do {                                                     \
    if (!(cond)) {                                         \
      fails++;                                             \
      std::printf("FAIL line %d: %s: ", __LINE__, #cond); \
      std::printf(__VA_ARGS__);                            \
      std::printf("\n");                                   \
    }                                                      \
  } while (0)

// The shape of the radio analysis: bytes, floats and a 64-bit field, ~180 B.
struct Payload {
  uint8_t levels[14];
  int8_t trace[128];
  float vu[2];
  uint32_t count;
  int64_t at;
};

static void fill(Payload &p, uint32_t k)
{
  for (auto &l : p.levels) l = (uint8_t)k;
  for (auto &t : p.trace) t = (int8_t)k;
  p.vu[0] = p.vu[1] = (float)k;
  p.count = k;
  p.at = (int64_t)k * 1000;
}

static bool whole(const Payload &p)
{
  uint32_t k = p.count;
  for (auto l : p.levels)
    if (l != (uint8_t)k) return false;
  for (auto t : p.trace)
    if (t != (int8_t)k) return false;
  return p.vu[0] == (float)k && p.vu[1] == (float)k && p.at == (int64_t)k * 1000;
}

struct Big {
  std::vector<uint32_t> v;  // non-trivial: needs the shared snapshot
  std::string tag;
};

int main()
{
  {
    MuxSnapshot<Payload, std::mutex> s;
    uint32_t g = 99;
    Payload p = s.read(g);
    CHECK(g == 0 && p.count == 0 && whole(p), "initial value is zero, generation 0");
    Payload w;
    fill(w, 7);
    s.publish(w);
    p = s.read(g);
    CHECK(g == 1 && p.count == 7 && whole(p), "one publish");
  }
  {
    // one writer, three readers: every copy is one publication, counts never go back
    MuxSnapshot<Payload, std::mutex> s;
    const uint32_t N = 200000;
    std::atomic<bool> done{ false };
    std::atomic<int> torn{ 0 }, backwards{ 0 };
    std::vector<std::thread> readers;
    for (int r = 0; r < 3; r++) {
      readers.emplace_back([&] {
        uint32_t last = 0;
        while (!done.load(std::memory_order_acquire)) {
          Payload p = s.read();
          if (!whole(p)) torn++;
          if (p.count < last) backwards++;
          last = p.count;
        }
      });
    }
    Payload w;
    for (uint32_t k = 1; k <= N; k++) {
      fill(w, k);
      s.publish(w);
    }
    done.store(true, std::memory_order_release);
    for (auto &t : readers) t.join();
    CHECK(torn == 0, "%d torn copies", torn.load());
    CHECK(backwards == 0, "%d copies older than one read before", backwards.load());
    uint32_t g;
    CHECK(s.read(g).count == N && g == N, "last publication wins");
  }
  {
    SharedSnapshot<Big, std::mutex> s;
    CHECK(!s.get() && s.gen() == 0, "empty before the first publish");
    // a held snapshot outlives its replacement
    s.publish(std::make_shared<const Big>(Big{ { 1, 2, 3 }, "one" }));
    auto held = s.get();
    s.publish(std::make_shared<const Big>(Big{ { 4 }, "two" }));
    CHECK(held->tag == "one" && held->v.size() == 3, "held snapshot unchanged after a publish");
    CHECK(s.get()->tag == "two" && s.gen() == 2, "readers get the new one");
  }
  {
    // writer replaces while readers hold and walk copies: each copy is internally consistent
    SharedSnapshot<Big, std::mutex> s;
    s.publish(std::make_shared<const Big>(Big{ std::vector<uint32_t>(64, 0), "0" }));
    std::atomic<bool> done{ false };
    std::atomic<int> bad{ 0 };
    std::vector<std::thread> readers;
    for (int r = 0; r < 3; r++) {
      readers.emplace_back([&] {
        while (!done.load(std::memory_order_acquire)) {
          auto p = s.get();
          uint32_t k = p->v[0];
          for (uint32_t x : p->v)
            if (x != k) bad++;
          if (p->tag != std::to_string(k)) bad++;
        }
      });
    }
    for (uint32_t k = 1; k <= 20000; k++) s.publish(std::make_shared<const Big>(Big{ std::vector<uint32_t>(64, k), std::to_string(k) }));
    done.store(true, std::memory_order_release);
    for (auto &t : readers) t.join();
    CHECK(bad == 0, "%d inconsistent shared snapshots", bad.load());
    CHECK(s.get()->v[0] == 20000, "last publication wins");
  }
  std::printf(fails ? "snapshot: %d failures\n" : "snapshot: all passed\n", fails);
  return fails ? 1 : 0;
}
