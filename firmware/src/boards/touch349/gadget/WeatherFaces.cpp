#ifdef BOARD_TOUCH349
#include "WeatherFaces.h"
#include <string.h>
#include <stdio.h>
#include <algorithm>
#include <esp_timer.h>
#include "Theme.h"
#include "../../../ui/scenes/px.h"
#include "../../../ui/scenes/look.h"
#include "../../../ui/scenes/surface.h"
#include "../../../app/settings/Settings.h"
#include "../../../ui/scenes/retro_scene.h"

using px::rgb;

namespace {
constexpr uint16_t WHITE = rgb(236, 236, 236);
constexpr uint16_t BLUE = rgb(136, 204, 255);

const char *pictureSky(Sky sky, bool day)
{
  switch (sky) {
    case Sky::PartCloud: return day ? "part" : "partn";
    case Sky::Cloud: case Sky::Fog: return "cloud";
    case Sky::Drizzle: case Sky::Rain: case Sky::Shower: return "rain";
    case Sky::Snow: return "snow";
    case Sky::Storm: return "storm";
    default: return day ? "clear" : "night";
  }
}

void weatherLayer(Sky sky, bool amiga)
{
  int grid = amiga ? 2 : 4;
  surface::clip(0, 0, surface::W, 132);
  int64_t now = (esp_timer_get_time() / 1000);
  uint32_t tick = (uint32_t)(now / 100);  // animation phase, wraps like the 32-bit ms counter did
  bool rain = sky == Sky::Rain || sky == Sky::Drizzle || sky == Sky::Shower || sky == Sky::Storm;
  if (rain || sky == Sky::Snow) {
    for (int i = 0; i < 28; i++) {
      int x = ((i * 83 + tick * (rain ? 2 : 1)) % (surface::W / grid)) * grid;
      int y = ((i * 37 + tick * (rain ? 4 : 1)) % 66) * 2;
      if (rain) {
        ui::fx::canvasFill(surface::canvas(), x, y, grid, 6, BLUE);
        ui::fx::canvasFill(surface::canvas(), x - grid, y + 6, grid, 2, BLUE);
      } else {
        ui::fx::canvasFill(surface::canvas(), x, y, grid, 6, WHITE);
        ui::fx::canvasFill(surface::canvas(), x - grid, y + 2, grid * 3, 2, WHITE);
      }
    }
  } else if (sky == Sky::Fog) {
    uint16_t grey = amiga ? rgb(187, 187, 204) : rgb(149, 149, 149);
    for (int i = 0; i < 5; i++) {
      int x = ((i * 53 + tick / 8) % (surface::W / grid + 40)) * grid - 40 * grid;
      ui::fx::canvasFill(surface::canvas(), x, 26 + i * 18, grid * (30 + i * 3), 2, grey);
    }
  }
  // A frame counter keeps the flash to two redraws, independent of the refresh interval.
  static int64_t nextFlash = 0;
  static uint8_t flashFrames = 0;
  if (sky == Sky::Storm) {
    if (!nextFlash) nextFlash = now + 4000;
    if ((now - nextFlash) >= 0) {
      flashFrames = 2;
      nextFlash = now + 4000 + (now / 17) % 5001;
    }
    if (flashFrames) {
      flashFrames--;
      for (int y = 8; y < 80; y += 18) ui::fx::canvasFill(surface::canvas(), 8, y, surface::W - 16, 2, WHITE);
      for (int i = 0; i < 10; i++) {
        int x = (520 / grid + (i < 5 ? -i : i - 10)) * grid;
        ui::fx::canvasFill(surface::canvas(), x, 10 + i * 6, grid * 3, 8, WHITE);
      }
    }
  } else { nextFlash = 0; flashFrames = 0; }
  surface::noClip();
}
}  // namespace

const uint16_t *WeatherFaces_Art(Sky sky, bool day, bool fresh, bool &changed)
{
  static Sky last_sky = Sky::Unknown;
  static bool last_day = true;
  static int last_theme = -1;
  bool moving = sky == Sky::Rain || sky == Sky::Drizzle || sky == Sky::Shower || sky == Sky::Storm || sky == Sky::Snow ||
                sky == Sky::Fog;
  int th = (int)theme::current();
  changed = fresh || moving || sky != last_sky || day != last_day || th != last_theme;
  if (changed) {
    last_sky = sky;
    last_day = day;
    last_theme = th;
    bool amiga = theme::current() == theme::AMIGA;
    char picture[32];
    snprintf(picture, sizeof(picture), "sky_%s_%s", pictureSky(sky, day), amiga ? "amiga" : theme::current() == theme::ATARI ? "atari" : "c64");
    if (!RetroPicture_Draw(picture)) surface::clear(scenes::look().pal.bg);
    weatherLayer(sky, amiga);
  }
  return surface::pixels();
}
#endif
