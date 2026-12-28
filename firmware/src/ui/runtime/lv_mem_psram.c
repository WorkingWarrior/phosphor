// LVGL's heap (CONFIG_LV_USE_CUSTOM_MALLOC): PSRAM through heap_caps, so LVGL objects, styles and draw buffers never
// take internal RAM, which Wi-Fi, the radio and DMA need (architecture/gui-lvgl/02-target-architecture.md section 7).
// LVGL runs in the main loop task only (no LVGL OS layer), so these need no lock of their own; heap_caps is thread-safe.
#include "lvgl.h"

#if LV_USE_STDLIB_MALLOC == LV_STDLIB_CUSTOM
#include <stdatomic.h>
#include "esp_heap_caps.h"
#include "lv_mem_psram.h"

#define LV_HEAP_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)

// What LVGL holds (heap block sizes, so allocator rounding included): written by the LVGL task, read by /diag.
static atomic_uint lv_used, lv_peak, lv_blocks;

static void counted(void *p, int sign)
{
  if (!p) return;
  unsigned n = (unsigned)heap_caps_get_allocated_size(p);
  if (sign > 0) {
    unsigned u = atomic_fetch_add_explicit(&lv_used, n, memory_order_relaxed) + n;
    atomic_fetch_add_explicit(&lv_blocks, 1, memory_order_relaxed);
    if (u > atomic_load_explicit(&lv_peak, memory_order_relaxed)) atomic_store_explicit(&lv_peak, u, memory_order_relaxed);
  } else {
    atomic_fetch_sub_explicit(&lv_used, n, memory_order_relaxed);
    atomic_fetch_sub_explicit(&lv_blocks, 1, memory_order_relaxed);
  }
}

unsigned lv_psram_used(void) { return atomic_load_explicit(&lv_used, memory_order_relaxed); }
unsigned lv_psram_peak(void) { return atomic_load_explicit(&lv_peak, memory_order_relaxed); }
unsigned lv_psram_blocks(void) { return atomic_load_explicit(&lv_blocks, memory_order_relaxed); }

void lv_mem_init(void) {}

void lv_mem_deinit(void) {}

lv_mem_pool_t lv_mem_add_pool(void *mem, size_t bytes)
{
  LV_UNUSED(mem);
  LV_UNUSED(bytes);
  return NULL;  // not supported: heap_caps owns the memory
}

void lv_mem_remove_pool(lv_mem_pool_t pool) { LV_UNUSED(pool); }

void *lv_malloc_core(size_t size)
{
  void *p = heap_caps_malloc(size, LV_HEAP_CAPS);
  counted(p, +1);
  return p;
}

void *lv_realloc_core(void *p, size_t new_size)
{
  // counted out before and back in after: on failure the old block stays and is counted again
  counted(p, -1);
  void *q = heap_caps_realloc(p, new_size, LV_HEAP_CAPS);
  counted(q ? q : (new_size ? p : NULL), +1);
  return q;
}

void lv_free_core(void *p)
{
  counted(p, -1);
  heap_caps_free(p);
}

void lv_mem_monitor_core(lv_mem_monitor_t *mon_p)
{
  multi_heap_info_t info;
  heap_caps_get_info(&info, LV_HEAP_CAPS);
  mon_p->total_size = info.total_free_bytes + info.total_allocated_bytes;
  mon_p->free_size = info.total_free_bytes;
  mon_p->free_biggest_size = info.largest_free_block;
  mon_p->free_cnt = info.free_blocks;
  mon_p->used_cnt = info.allocated_blocks;
  mon_p->max_used = mon_p->total_size - info.minimum_free_bytes;
  mon_p->used_pct = mon_p->total_size ? (uint8_t)(100 - (100ULL * info.total_free_bytes) / mon_p->total_size) : 0;
  mon_p->frag_pct = info.total_free_bytes ? (uint8_t)(100 - (100ULL * info.largest_free_block) / info.total_free_bytes) : 0;
}

lv_result_t lv_mem_test_core(void) { return heap_caps_check_integrity(LV_HEAP_CAPS, false) ? LV_RESULT_OK : LV_RESULT_INVALID; }

#endif
