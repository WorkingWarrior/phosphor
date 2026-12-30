#pragma once
// The page on screen (from Touch349Ui.cpp, GUI refactor stage 5): which native screen shows model::nav()'s page, the
// overlays over it (brightness, volume, banner), the Wi-Fi setup steps and notices. In Degraded (the UI runtime has no
// LVGL) a plain text page (degraded.h) is drawn into the canvas and sent as it is. The panel's light and power state
// belong to the composition root (app/display_policy) and are read through Panel. LVGL's task only.
#include <cstdint>

#include "../../model/ui_model.h"

namespace ui::screens {

struct Panel {
  bool (*on)();           // the screen is on (lit, or lighting up)
  bool (*take_unfold)();  // the next picture comes in with the power-on transition: true once
  void (*light)();        // the backlight to its level, at once (a native page after power-on)
  void (*unfold)(const uint16_t *picture);  // Degraded after power-on: the transition into picture, played now
  int (*level)();         // the brightness the overlay shows while it is up, -1 when it is not
  const int *levels;      // the brightness steps the overlay marks
  int level_count;
};

// Set once at start. canvas: the Degraded pages' buffer (WxH RGB565), also the pixel scenes' canvas.
void beginRender(const Panel &panel, uint16_t *canvas);
// The page model::nav() names. image: the pushed picture (/image), WxH RGB565.
void render(const model::Time &now, const uint16_t *image);
// Shown by code that then blocks the loop (the portal, a restart, a cut-off): to the panel at once.
void showSetup(const char *ap_name);
void showNotice(const char *title, const char *line);

}  // namespace ui::screens
