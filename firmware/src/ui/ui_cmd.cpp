#include "ui_cmd.h"

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

namespace ui::cmd {
namespace {

// Created on first use (by the first post or take, whichever task comes first); a function-local static is
// initialised once, thread-safely.
QueueHandle_t queue()
{
  static QueueHandle_t q = xQueueCreate(DEPTH, sizeof(Cmd));
  return q;
}

}  // namespace

bool post(const Cmd &c) { return queue() && xQueueSend(queue(), &c, 0) == pdTRUE; }

bool take(Cmd &c) { return queue() && xQueueReceive(queue(), &c, 0) == pdTRUE; }

}  // namespace ui::cmd
