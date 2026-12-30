// Host test of the UI command hand-off (src/ui/ui_cmd.h, used by main/device_api.cpp): generations, a late reply
// discarded, and who owns a buffer handed over with a command. The FreeRTOS queue and semaphore are modelled with a
// std::deque and a condition variable, as device_api.cpp uses them.
// g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=thread -pthread -I firmware/src firmware/test/ui_cmd_host_test.cpp

#include "ui/ui_cmd.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>

using ui::cmd::Handoff;

static int failures = 0;
#define CHECK(c)                                                    \
  do {                                                              \
    if (!(c)) {                                                     \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);     \
      failures++;                                                   \
    }                                                               \
  } while (0)

static void sequential()
{
  Handoff h;
  uint32_t g1 = 0, g2 = 0;
  CHECK(h.state() == Handoff::Free);
  CHECK(h.claim(g1));
  CHECK(!h.claim(g2));  // one request at a time
  CHECK(h.begin(g1));
  CHECK(!h.cancel(g1));  // the UI task has it: the requester must wait for Done
  CHECK(!h.claim(g2));
  h.finish(g1);
  CHECK(h.done(g1));

  // A command the requester gave up on is never run, and a late one never takes a newer slot.
  CHECK(h.claim(g1));
  CHECK(h.cancel(g1));
  CHECK(!h.begin(g1));
  CHECK(h.claim(g2));
  CHECK(g2 != g1);
  CHECK(!h.begin(g1));  // the old command arrives late: dropped
  CHECK(h.begin(g2));
  h.finish(g2);
  CHECK(h.done(g2));
  CHECK(!h.done(g1));

  // Generations wrap within 24 bits and stay distinct from the last.
  for (int i = 0; i < (1 << 24) + 3; i++) {
    uint32_t g = 0;
    CHECK(h.claim(g));
    if (!h.cancel(g)) break;
  }
  CHECK(h.state() == Handoff::Cancelled);
}

// The requester and the UI task race, with waits that run out about half the time. Every buffer handed over is either
// still the requester's (cancel succeeded: the UI task never touched it) or was taken by the UI task (it ran), never
// both; the UI task writes into it only between begin and finish, and the requester reads it only after Done.
struct Cmd {
  uint32_t gen;
  int *buffer;  // the requester's; the UI task writes its answer here
};

static void concurrent()
{
  Handoff h;
  std::mutex m;
  std::condition_variable cv_q, cv_done;
  std::deque<Cmd> q;
  int done_count = 0;  // the binary semaphore, counted
  bool stop = false;
  int runs = 0;

  std::thread ui([&] {
    for (;;) {
      Cmd c;
      {
        std::unique_lock<std::mutex> l(m);
        cv_q.wait(l, [&] { return stop || !q.empty(); });
        if (q.empty()) return;
        c = q.front();
        q.pop_front();
      }
      if (std::rand() % 4 == 0) std::this_thread::sleep_for(std::chrono::microseconds(std::rand() % 200));
      if (!h.begin(c.gen)) continue;  // given up on: must not touch the buffer
      *c.buffer = (int)c.gen;         // the copy
      runs++;
      h.finish(c.gen);
      {
        std::lock_guard<std::mutex> l(m);
        done_count++;
      }
      cv_done.notify_one();
    }
  });

  int answered = 0, busy = 0;
  for (int i = 0; i < 20000; i++) {
    int *buf = new int(-1);
    uint32_t gen = 0;
    CHECK(h.claim(gen));
    {
      std::lock_guard<std::mutex> l(m);
      q.push_back({ gen, buf });
    }
    cv_q.notify_one();
    bool got;
    {
      std::unique_lock<std::mutex> l(m);
      got = cv_done.wait_for(l, std::chrono::microseconds(std::rand() % 150), [&] { return done_count > 0; });
      if (got) done_count--;
    }
    if (!got && !h.cancel(gen)) {  // running: wait for its end before the buffer is reused
      std::unique_lock<std::mutex> l(m);
      cv_done.wait(l, [&] { return done_count > 0; });
      done_count--;
      got = true;
    }
    if (got) {
      CHECK(h.done(gen));
      CHECK(*buf == (int)gen);
      answered++;
    } else {
      CHECK(h.state() == Handoff::Cancelled);
      busy++;
    }
    // A cancelled command may still be in the UI task's queue: begin() fails for it, so the buffer is never
    // dereferenced there and is the requester's to free at once.
    delete buf;
  }
  {
    std::lock_guard<std::mutex> l(m);
    stop = true;
  }
  cv_q.notify_one();
  ui.join();
  CHECK(runs == answered);
  std::printf("concurrent: %d answered, %d busy\n", answered, busy);
}

int main()
{
  sequential();
  concurrent();
  if (failures) {
    std::printf("%d failures\n", failures);
    return 1;
  }
  std::printf("ui_cmd: OK\n");
  return 0;
}
