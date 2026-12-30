#pragma once

#include <stdint.h>
#include <string>
#include <math.h>

// build.sh passes the release tag (or git describe) as -DFW_VERSION; "dev" is what a build outside it reports.
#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif

struct DeviceState {
  std::string name;                    // hostname and mDNS name, e.g. phosphor-1a2b
  uint8_t *image = nullptr;       // pushed image, hal::board::FRAME_BYTES in PSRAM
  bool dirty = true;              // full redraw requested
  float temp_c = NAN;
  float humi = NAN;
  float batt_v = 0;
  int batt_pct = -1;
  bool charging = false;          // on the charger (inferred from the battery voltage)
};

extern DeviceState state;
