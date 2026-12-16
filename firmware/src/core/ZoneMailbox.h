#pragma once

// Hand-off of the time zone from its producers to the main loop, which alone works out and applies the TZ string
// (settings::tick). Producers: the weather task (setZone: the IANA name and UTC offset its service reported) and the
// settings (apply: a new city or a new tz= override, so the string must be worked out again). The consumer takes a
// consistent snapshot of the latest report together with its generation in one critical section, and acknowledges that
// generation only once it has applied it. A report published at any moment in between carries a newer generation, so
// it is still pending at the next take(): nothing is lost, whatever the interleaving, and nothing is applied twice.
// (The former code read the report and cleared a "dirty" flag in two separate critical sections: a report published
// between them was dropped.)
//
// No ESP dependency: Lock is any type with lock()/unlock() (a portMUX on the board, a std::mutex in the host test,
// firmware/test/zone_mailbox_host_test.cpp). The critical sections copy at most ZONE_NAME_MAX bytes and never block.

#include <cstdint>
#include <cstring>
#include <ctime>

#define ZONE_NAME_MAX 48
#define ZONE_OFF_UNKNOWN 0x7fffffff

struct ZoneReport {
  char name[ZONE_NAME_MAX] = "";   // IANA zone name, "" when the service gave none
  int32_t off = ZONE_OFF_UNKNOWN;  // UTC offset in seconds, ZONE_OFF_UNKNOWN before the first report
  time_t at = 0;                   // when it was reported (UTC); 0 = the clock was not set then
};

template <class Lock>
class ZoneMailbox {
 public:
  // Producer: a new report from the weather service.
  void publish(const char *name, int32_t off, time_t at)
  {
    lock_.lock();
    size_t n = name ? strnlen(name, ZONE_NAME_MAX - 1) : 0;
    memcpy(report_.name, name ? name : "", n);
    report_.name[n] = 0;
    report_.off = off;
    report_.at = at;
    gen_++;
    lock_.unlock();
  }

  // Producer: the report is unchanged, but what it is turned into may be (new settings).
  void invalidate()
  {
    lock_.lock();
    gen_++;
    lock_.unlock();
  }

  // Consumer: the latest report and its generation, taken together. True when that generation is not acknowledged yet.
  bool take(ZoneReport &out, uint32_t &gen)
  {
    lock_.lock();
    out = report_;
    gen = gen_;
    lock_.unlock();
    return gen != acked_;
  }

  // Consumer only (one task): the generation returned by take() has been applied. A newer one stays pending.
  void ack(uint32_t gen) { acked_ = gen; }

 private:
  Lock lock_;
  ZoneReport report_;
  uint32_t gen_ = 1;    // starts pending, so the first tick() works the zone out once
  uint32_t acked_ = 0;  // touched by the consumer only
};
