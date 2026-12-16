#pragma once

// Lock types for core/Snapshot.h on the board.

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <atomic>

// Critical section: for copies of at most ~256 B that never block (usable from both cores, not from an ISR here).
struct PortMuxLock {
  portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
  void lock() { portENTER_CRITICAL(&mux); }
  void unlock() { portEXIT_CRITICAL(&mux); }
};

// FreeRTOS mutex: for a pointer copy that may touch a shared_ptr's count (no allocation under it). Created on first
// use, so a static instance needs no init order.
struct RtosMutex {
  std::atomic<SemaphoreHandle_t> h{ nullptr };
  void lock()
  {
    SemaphoreHandle_t m = h.load(std::memory_order_acquire);
    if (!m) {
      SemaphoreHandle_t n = xSemaphoreCreateMutex();
      if (h.compare_exchange_strong(m, n, std::memory_order_acq_rel)) {
        m = n;
      } else {
        vSemaphoreDelete(n);  // another task created it first; m holds that one
      }
    }
    xSemaphoreTake(m, portMAX_DELAY);
  }
  void unlock() { xSemaphoreGive(h.load(std::memory_order_acquire)); }
};
