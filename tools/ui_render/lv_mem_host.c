// LVGL's allocator hooks (CONFIG_LV_USE_CUSTOM_MALLOC) on the host: the C library. The firmware's are
// ui/runtime/lv_mem_psram.c.
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
void lv_mem_init(void) {}
void lv_mem_deinit(void) {}
void *lv_malloc_core(size_t s) { return malloc(s); }
void *lv_realloc_core(void *p, size_t s) { return realloc(p, s); }
void lv_free_core(void *p) { free(p); }
void lv_mem_monitor_core(void *m) { (void)m; }
int lv_mem_test_core(void) { return 0; }
void *lv_mem_add_pool(void *m, size_t b) { (void)m; (void)b; return 0; }
void lv_mem_remove_pool(void *p) { (void)p; }
