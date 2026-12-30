#pragma once

// The composition root's side of the pages (model/pages, model/apps, model/settings_menu): what they need from core,
// hal and ui comes through model::Host (model/host.h), filled here; their start-up order; the board clock's time as the
// model's.

#include <cstdint>
#include "../src/app/NightPolicy.h"
#include "../src/core/Board.h"
#include "../src/hal/i2c_bsp.h"
#include "../src/model/host.h"

// Starts the pages' services and loads their saved state (settings, theme, alarm and timer, radio, hints, weather,
// update check, motion), with canvas as the pixel scenes' surface. Once, from the board's begin().
void pagesBegin(uint16_t *canvas, I2cMasterBus *bus, void (*amp)(bool));
model::Time modelTime(const DateTime &now);
// The pages' part of the night-sleep decision (app/NightPolicy.h).
NightInputs pagesNightInputs(const DateTime &now);
