#pragma once
// The weather page (batch 3a): temperature, condition, humidity and wind, and the next three days, over the sky (the
// VFD's dot-matrix sky, the machines' picture). Internal to ui/screens.
#include <cstdint>

#include "lvgl.h"
#include "../../model/views.h"
#include "../theme/theme_def.h"

namespace ui::screens {

// What the legacy renderer still draws under the page: the machines' sky picture, the VFD's sky matrix cells
// (100 x 34 RGB565 values, 0 unlit) with the dot colors that glow (RGB565).
struct WeatherArt {
  const uint16_t *picture = nullptr;
  bool picture_changed = false;
  const uint16_t *sky = nullptr;
  uint16_t sky_unlit = 0, glow_key[2] = {}, glow[2] = {};
};

struct WeatherScreen;
WeatherScreen *weatherCreate(lv_obj_t *parent, const theme::ThemeDef &t);
void weatherUpdate(WeatherScreen *s, const model::WeatherView &v, const WeatherArt &art);
void weatherDelete(WeatherScreen *s);

// The forecast view (a tap on the weather page): the next three days side by side, big, on the theme's surface.
struct ForecastScreen;
ForecastScreen *forecastCreate(lv_obj_t *parent, const theme::ThemeDef &t);
void forecastUpdate(ForecastScreen *s, const model::WeatherView &v);
void forecastDelete(ForecastScreen *s);

}  // namespace ui::screens
