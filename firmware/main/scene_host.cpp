#include "scene_host.h"
#include "../src/app/motion/Motion.h"
#include "../src/app/radio/Radio.h"
#include "../src/app/settings/Settings.h"
#include "../src/app/weather/Weather.h"
#include "../src/boards/touch349/gadget/SettingsUi.h"
#include "../src/ui/scenes/host.h"

static bool raining()
{
  WeatherNow w = Weather_Get();
  return w.valid && (w.sky == Sky::Rain || w.sky == Sky::Drizzle || w.sky == Sky::Shower || w.sky == Sky::Storm);
}

static const scenes::Host HOST = {
  Motion_Ok,
  Motion_Gravity,
  Motion_Shake,
  Motion_TakeKnock,
  [](int hz, int ms, int count, int gap_ms) { Radio_Beep(hz, ms, count, gap_ms); },
  Radio_Ready,
  Radio_Active,
  settings::focusMin,
  settings::shortMin,
  settings::longMin,
  settings::version,
  raining,
  SettingsUi_Holidays,
  [](const char *key) { return T(key); },
};

void sceneHostInstall() { scenes::setHost(HOST); }
