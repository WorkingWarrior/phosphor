// Host test for the time-zone hand-off (core/ZoneMailbox.h) between the weather task / settings and the main loop:
// a report published between the consumer's take() and its ack() is never lost (the P1 race of the former
// read-then-clear-flag code), nothing is applied twice, and under two real threads the last report always wins.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -pthread -I firmware/src -o /tmp/zone_mailbox firmware/test/zone_mailbox_host_test.cpp && /tmp/zone_mailbox
//   (also clean under -fsanitize=thread instead of address,undefined)

#include "core/ZoneMailbox.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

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

using Box = ZoneMailbox<std::mutex>;

int main()
{
  {
    // nothing reported yet: pending once (so the first tick looks), but with an unknown offset
    Box b;
    ZoneReport r;
    uint32_t g;
    CHECK(b.take(r, g) && r.off == ZONE_OFF_UNKNOWN && r.name[0] == 0, "initial state");
    b.ack(g);
    CHECK(!b.take(r, g), "pending after ack with no report");
  }
  {
    // the race of the review: take(), then a new report, then ack() of the taken generation -> the new one is pending
    Box b;
    ZoneReport r;
    uint32_t g;
    b.publish("Europe/Warsaw", 3600, 1767225600);
    CHECK(b.take(r, g) && r.off == 3600 && !strcmp(r.name, "Europe/Warsaw"), "first report");
    b.publish("America/New_York", -18000, 1767229200);  // published while the consumer works on the first one
    b.ack(g);
    uint32_t g2;
    CHECK(b.take(r, g2), "report published between take and ack was lost");
    CHECK(g2 != g && r.off == -18000 && !strcmp(r.name, "America/New_York") && r.at == 1767229200, "wrong snapshot");
    b.ack(g2);
    CHECK(!b.take(r, g2), "applied twice");
  }
  {
    // settings change (invalidate) between take and ack: still pending, with the same report
    Box b;
    ZoneReport r;
    uint32_t g;
    b.publish("Europe/Istanbul", 10800, 1767225600);
    b.take(r, g);
    b.invalidate();
    b.ack(g);
    CHECK(b.take(r, g) && r.off == 10800, "invalidate between take and ack was lost");
  }
  {
    // not acknowledged (clock not set yet): stays pending with the latest data
    Box b;
    ZoneReport r;
    uint32_t g;
    b.publish("Europe/Warsaw", 3600, 0);
    b.take(r, g);
    CHECK(b.take(r, g) && r.at == 0, "unacknowledged report not pending");
  }
  {
    // names: nullptr, and one longer than the buffer (truncated, always terminated)
    Box b;
    ZoneReport r;
    uint32_t g;
    b.publish(nullptr, 0, 1);
    b.take(r, g);
    CHECK(r.name[0] == 0, "nullptr name");
    std::string longname(200, 'x');
    b.publish(longname.c_str(), 0, 1);
    b.take(r, g);
    CHECK(strlen(r.name) == ZONE_NAME_MAX - 1, "long name: %zu", strlen(r.name));
  }
  {
    // two threads: the producer publishes N reports whose name encodes the offset; the consumer takes, checks that
    // every snapshot is consistent (name matches offset and time), and acks. After the producer stops, the consumer
    // must end on the very last report.
    Box b;
    const int N = 200000;
    std::atomic<bool> done{ false };
    int torn = 0, last_seen = -1;
    std::thread consumer([&] {
      for (;;) {
        bool fin = done.load();
        ZoneReport r;
        uint32_t g;
        if (b.take(r, g) && r.off != ZONE_OFF_UNKNOWN) {
          if (std::to_string(r.off) != r.name || r.at != (time_t)r.off * 2) torn++;
          last_seen = r.off;
          b.ack(g);
        } else if (fin) {
          break;
        }
      }
    });
    for (int i = 0; i < N; i++) b.publish(std::to_string(i).c_str(), i, (time_t)i * 2);
    done.store(true);
    consumer.join();
    CHECK(torn == 0, "%d torn snapshots", torn);
    CHECK(last_seen == N - 1, "last report lost: ended on %d", last_seen);
  }

  std::printf("%s: %d failure(s)\n", fails ? "FAILED" : "ok", fails);
  return fails ? 1 : 0;
}
