#pragma once

// What the pixel scenes read from the rest of the device (motion, the speaker, the pomodoro durations, the weather, the
// holidays, translations), as a table of functions the composition root fills in. The scenes stay free of app/ (02
// section 2); a host test gives them its own.

#include <stdint.h>

namespace scenes {

struct Host {
  bool (*motion_ok)();                             // the accelerometer works
  void (*gravity)(float &x, float &y, float &z);  // in g, screen axes
  float (*shake)();                                // 0..1
  bool (*take_knock)();                            // a knock since the last call
  void (*beep)(int hz, int ms, int count, int gap_ms);
  bool (*radio_ready)();                           // the speaker path is up
  bool (*radio_active)();                          // a stream plays (or is starting)
  int (*focus_min)();                              // pomodoro durations, minutes
  int (*short_min)();
  int (*long_min)();
  uint32_t (*settings_version)();                  // goes up on every settings change
  bool (*raining)();                               // the current weather is rain, drizzle, showers or a storm
  bool (*holidays)();                              // the snow globe's holiday extras are on
  const char *(*translate)(const char *key);       // the language's text for an English key
};

// Set once at start, before any scene draws; the table must outlive the scenes.
void setHost(const Host &host);
const Host &host();

// A translated key (the i18n check finds the T("...") calls in the scenes as in the rest of the firmware).
__attribute__((format_arg(1))) inline const char *T(const char *key) { return host().translate(key); }

inline void beep(int hz, int ms, int count = 1, int gap_ms = 120) { host().beep(hz, ms, count, gap_ms); }

}  // namespace scenes
