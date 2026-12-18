#include "Diag.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace diag {

namespace {

constexpr int MAX_PAGES = 32;
constexpr uint32_t NONE = UINT32_MAX;

std::atomic<uint32_t> wakes{0};
std::atomic<uint32_t> rendered{0}, render_last{0}, render_max{0}, render_sum{0};
std::atomic<uint32_t> composed{0}, compose_last{0}, compose_max{0}, compose_sum{0};
std::atomic<uint32_t> pushed{0}, push_last{0}, push_max{0}, push_sum{0};
uint32_t nested_us = 0;
std::atomic<UiHeap (*)()> ui_heap{nullptr};  // compose and transfer time since renderBegin(); main loop task only
std::atomic<uint32_t> flush_timeouts{0};
std::atomic<uint32_t> page_frames[MAX_PAGES];

std::atomic<bool> radio_armed{false};
std::atomic<uint32_t> underruns{0}, dry{0};
std::atomic<uint32_t> ring_min{NONE}, ring_min_window{NONE};

void raiseTo(std::atomic<uint32_t> &a, uint32_t v)
{
  uint32_t cur = a.load(std::memory_order_relaxed);
  while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {
  }
}

void lowerTo(std::atomic<uint32_t> &a, uint32_t v)
{
  uint32_t cur = a.load(std::memory_order_relaxed);
  while (v < cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {
  }
}

uint32_t get(const std::atomic<uint32_t> &a)
{
  return a.load(std::memory_order_relaxed);
}

void add(std::string &s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void add(std::string &s, const char *fmt, ...)
{
  char buf[160];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (n > 0) s.append(buf, n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1);
}

void heap(std::string &s, const char *name, uint32_t caps, bool last)
{
  add(s, "\"%s\":{\"free\":%u,\"min\":%u,\"largest\":%u}%s", name, (unsigned)heap_caps_get_free_size(caps),
      (unsigned)heap_caps_get_minimum_free_size(caps), (unsigned)heap_caps_get_largest_free_block(caps), last ? "" : ",");
}

// The previous call, for rates over the window between two calls (the HTTP task is the only caller).
struct Window {
  int64_t at_us = 0;
  uint32_t wakes = 0, rendered = 0, composed = 0, pushed = 0;
  uint32_t pages[MAX_PAGES] = {};
  uint32_t run_total = 0;
  struct Task {
    TaskHandle_t h;
    uint32_t run;
  } tasks[32] = {};
  int ntasks = 0;
} prev;

}  // namespace

void loopWake() { wakes.fetch_add(1, std::memory_order_relaxed); }

void renderBegin() { nested_us = 0; }

void setUiHeapSource(UiHeap (*source)()) { ui_heap.store(source, std::memory_order_release); }

void frameRendered(int page, uint32_t us)
{
  us = us > nested_us ? us - nested_us : 0;
  rendered.fetch_add(1, std::memory_order_relaxed);
  render_sum.fetch_add(us, std::memory_order_relaxed);
  render_last.store(us, std::memory_order_relaxed);
  raiseTo(render_max, us);
  if (page >= 0 && page < MAX_PAGES) page_frames[page].fetch_add(1, std::memory_order_relaxed);
}

void frameComposed(uint32_t us)
{
  nested_us += us;
  composed.fetch_add(1, std::memory_order_relaxed);
  compose_sum.fetch_add(us, std::memory_order_relaxed);
  compose_last.store(us, std::memory_order_relaxed);
  raiseTo(compose_max, us);
}

void framePushed(uint32_t us)
{
  nested_us += us;
  pushed.fetch_add(1, std::memory_order_relaxed);
  push_sum.fetch_add(us, std::memory_order_relaxed);
  push_last.store(us, std::memory_order_relaxed);
  raiseTo(push_max, us);
}

void flushTimeout(uint32_t us)
{
  nested_us += us;
  flush_timeouts.fetch_add(1, std::memory_order_relaxed);
}

void radioArm(bool playing) { radio_armed.store(playing, std::memory_order_relaxed); }

void radioRingFill(uint32_t bytes)
{
  lowerTo(ring_min, bytes);
  lowerTo(ring_min_window, bytes);
}

void radioDry() { dry.fetch_add(1, std::memory_order_relaxed); }

void radioUnderrunFromIsr()
{
  // 32-bit atomics are lock-free on the S3 (S32C1I), so this is safe in an interrupt.
  if (radio_armed.load(std::memory_order_relaxed)) underruns.fetch_add(1, std::memory_order_relaxed);
}

std::string json(const char *const *page_names, int pages)
{
  int64_t now_us = esp_timer_get_time();
  double win_s = (now_us - prev.at_us) / 1e6;
  if (win_s <= 0) win_s = 1e-6;
  auto rate = [&](uint32_t now, uint32_t before) { return (now - before) / win_s; };

  std::string s;
  s.reserve(2048);
  uint32_t w = get(wakes), r = get(rendered), p = get(pushed);
  add(s, "{\"uptime_ms\":%lld,\"window_ms\":%lld,", (long long)(now_us / 1000), (long long)((now_us - prev.at_us) / 1000));
  add(s, "\"loop\":{\"wakes\":%u,\"wakes_per_s\":%.1f},", (unsigned)w, rate(w, prev.wakes));
  uint32_t c = get(composed);
  // *_us_avg: mean over the window of the spans counted in it (sums reset on every read)
  auto avg = [](std::atomic<uint32_t> &sum, uint32_t n) {
    uint32_t t = sum.exchange(0, std::memory_order_relaxed);
    return n ? (unsigned)(t / n) : 0u;
  };
  add(s, "\"frames\":{\"rendered\":%u,\"fps\":%.1f,\"render_us_last\":%u,\"render_us_max\":%u,\"render_us_avg\":%u,",
      (unsigned)r, rate(r, prev.rendered), (unsigned)get(render_last),
      (unsigned)render_max.exchange(0, std::memory_order_relaxed), avg(render_sum, r - prev.rendered));
  add(s, "\"composed\":%u,\"compose_us_last\":%u,\"compose_us_max\":%u,\"compose_us_avg\":%u,", (unsigned)c,
      (unsigned)get(compose_last), (unsigned)compose_max.exchange(0, std::memory_order_relaxed),
      avg(compose_sum, c - prev.composed));
  add(s, "\"pushed\":%u,\"push_fps\":%.1f,\"push_us_last\":%u,\"push_us_max\":%u,\"push_us_avg\":%u,"
         "\"flush_timeouts\":%u,\"pages\":{",
      (unsigned)p, rate(p, prev.pushed), (unsigned)get(push_last), (unsigned)push_max.exchange(0, std::memory_order_relaxed),
      avg(push_sum, p - prev.pushed), (unsigned)get(flush_timeouts));
  bool first = true;
  for (int i = 0; i < pages && i < MAX_PAGES; i++) {
    uint32_t n = get(page_frames[i]);
    if (!n) continue;
    add(s, "%s\"%s\":{\"frames\":%u,\"fps\":%.1f}", first ? "" : ",", page_names[i], (unsigned)n, rate(n, prev.pages[i]));
    prev.pages[i] = n;
    first = false;
  }
  s += "}},";
  uint32_t rmin = get(ring_min), rwin = ring_min_window.exchange(NONE, std::memory_order_relaxed);
  add(s, "\"radio\":{\"playing\":%s,\"underruns\":%u,\"dry\":%u,\"ring_min\":%ld,\"ring_min_window\":%ld},",
      radio_armed.load(std::memory_order_relaxed) ? "true" : "false", (unsigned)get(underruns), (unsigned)get(dry),
      rmin == NONE ? -1L : (long)rmin, rwin == NONE ? -1L : (long)rwin);
  s += "\"heap\":{";
  heap(s, "internal", MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT, false);
  heap(s, "dma", MALLOC_CAP_DMA, false);
  heap(s, "psram", MALLOC_CAP_SPIRAM, true);
  if (auto src = ui_heap.load(std::memory_order_acquire)) {
    UiHeap u = src();
    add(s, ",\"lvgl\":{\"used\":%u,\"peak\":%u,\"blocks\":%u}", (unsigned)u.used, (unsigned)u.peak, (unsigned)u.blocks);
  }
  s += "},\"tasks\":[";

  // Stack high-water marks (bytes still never used) and the share of CPU time over the window, of both cores.
  UBaseType_t n = uxTaskGetNumberOfTasks() + 2;
  TaskStatus_t *st = (TaskStatus_t *)malloc(n * sizeof(TaskStatus_t));
  uint32_t total = 0;
  int got = st ? uxTaskGetSystemState(st, n, &total) : 0;
  uint32_t dtotal = (total - prev.run_total) * portNUM_PROCESSORS;
  Window::Task next[32];
  int nnext = 0;
  for (int i = 0; i < got; i++) {
    uint32_t before = 0;
    for (int j = 0; j < prev.ntasks; j++) {
      if (prev.tasks[j].h == st[i].xHandle) before = prev.tasks[j].run;
    }
    uint32_t pm = dtotal ? (uint32_t)((uint64_t)(st[i].ulRunTimeCounter - before) * 1000 / dtotal) : 0;
    add(s, "%s{\"name\":\"%s\",\"prio\":%u,\"stack_free\":%u,\"cpu_pm\":%u}", i ? "," : "", st[i].pcTaskName,
        (unsigned)st[i].uxCurrentPriority, (unsigned)st[i].usStackHighWaterMark, (unsigned)pm);
    if (nnext < 32) next[nnext++] = {st[i].xHandle, st[i].ulRunTimeCounter};
  }
  free(st);
  s += "]}\n";

  prev.at_us = now_us;
  prev.wakes = w;
  prev.rendered = r;
  prev.composed = c;
  prev.pushed = p;
  prev.run_total = total;
  for (int i = 0; i < nnext; i++) prev.tasks[i] = next[i];
  prev.ntasks = nnext;
  return s;
}

}  // namespace diag
