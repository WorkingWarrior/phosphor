#pragma once
// Accounting of LVGL's heap (lv_mem_psram.c): bytes and blocks LVGL holds now, and the most it has held since boot.
// Any task may read them.
#ifdef __cplusplus
extern "C" {
#endif
unsigned lv_psram_used(void);
unsigned lv_psram_peak(void);
unsigned lv_psram_blocks(void);
#ifdef __cplusplus
}
#endif
