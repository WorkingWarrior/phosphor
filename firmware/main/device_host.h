#pragma once
// The composition root's side of the device (from Touch349Board, GUI refactor stage 5): the start-up order of the
// board, the UI runtime, the screen policy (app/display_policy.h), the buttons (app/buttons.h), the power manager
// (app/power.h) and the pages; the host tables those are wired through; the loop's device steps.
#include <cstdint>
#include "../src/core/DateTime.h"

// Once, from setup(). False when the frame buffers did not fit (nothing after them was started, as before stage 5).
bool deviceBegin();
DateTime deviceNow();  // the board clock (hal/rtc.h)
void deviceSetTime(const DateTime &t);
void deviceReadSensors();  // the battery into state (the 3.49 has no temperature or humidity sensor)
// Every loop round, before the pages draw: the screen-off steps, the buttons, the glass, the pages' tick (so a
// gesture's page change or redraw is drawn on the same round).
void deviceTick(const DateTime &now);
void deviceRender(const DateTime &now);  // the page (ui/screens/render.h)
uint32_t deviceFrameMs();  // redraw period of the page on screen, 0 = only on a change (and always with the screen off)
uint32_t deviceIdleMs();   // how long the loop may sleep for the device's own steps
void deviceSleepIfDue();   // once a second is enough: app::Power's tick with the idle condition
void deviceShowSetup(const char *ap_name);
void deviceShowNotice(const char *title, const char *line);
