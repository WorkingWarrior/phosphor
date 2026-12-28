#pragma once
// The native screens (architecture/gui-lvgl/02-target-architecture.md 4.8): one at a time in the runtime's native layer,
// built for the current theme from the model's views. LVGL's task only; nothing here when the runtime is Degraded.
#include <cstdint>

#include "../../model/views.h"
#include "../theme/theme_def.h"
#include "blackjack_screen.h"
#include "fener_screen.h"
#include "runner_screen.h"
#include "radio_screen.h"
#include "scene_screen.h"
#include "settings_screen.h"
#include "system_screen.h"
#include "weather_screen.h"

namespace ui::screens {

enum class Kind : uint8_t { None, Clock, Timer, Weather, Radio, Scene, Menu, Tool, Blackjack, Fener, Runner, System, Settings, Forecast, Gallery };

// The theme switch (02 5.5): the screen and the overlays go, the styles are rebuilt, the next show builds anew. Every
// screen is built for the theme given here; until the first call there is none and every show returns false.
void setTheme(const theme::ThemeDef &t);
// The theme the screens are built for, nullptr before the first setTheme (the overlays take it from here).
const theme::ThemeDef *themeDef();
// Shows the clock (building it when another or no screen is up) and updates it; art: a 640x172 RGB565 picture to
// show behind it (the machine themes' scenes), nullptr for the theme's surface. False in Degraded.
bool clock(const model::ClockView &v, const uint16_t *art);
// Shows the egg timer; art: the legacy picture and rocket, art_changed: its pixels changed. False in Degraded.
bool timer(const model::TimerView &v, const uint16_t *art, bool art_changed);
// Shows the weather page over the legacy sky (art). False in Degraded.
bool weather(const model::WeatherView &v, const WeatherArt &art);
// Shows the weather page's forecast view (the next three days). False in Degraded.
bool forecast(const model::WeatherView &v);
// Shows the radio page; art: the Amiga's backdrop and the companion's cells. False in Degraded.
bool radio(const model::RadioView &v, const RadioArt &art);
// Shows an ambient scene: its pixels from art (the same raster for every scene: the board's current one), the corner
// text and the frame from v. False in Degraded.
bool scene(const model::SceneView &v, const SceneArt &art);
// Shows the Tools or Play menu (rebuilt when the tiles differ). False in Degraded.
bool menu(const model::MenuView &v);
// Shows a tool of the Tools page (rebuilt when the tool differs). False in Degraded.
bool tool(const model::ToolView &v);
// Shows the Blackjack game, its dealer from art. False in Degraded.
bool blackjack(const model::BlackjackView &v, const BlackjackArt &art);
// Shows the lighthouse keeper game; art is read when the screen is made. False in Degraded.
bool fener(const model::FenerView &v, const FenerArt &art);
// Shows the endless runner; art is read when the screen is made. False in Degraded.
bool runner(const model::RunnerView &v, const RunnerArt &art);
// The system pages (batch 3e): device information (updated in place), a message, a notice, the Wi-Fi setup (each
// made anew when its texts change), a pushed picture. False in Degraded.
bool info(const model::InfoView &v);
bool message(const model::MessageView &v);
bool notice(const model::NoticeView &v);
bool setup(const model::SetupView &v);
bool image(const uint16_t *px);
// The settings page (batch 3e): the list updated in place, the right panel made anew when it changes. False in Degraded.
bool settings(const model::SettingsView &v);
// The development gallery (CONFIG_PHOSPHOR_UI_GALLERY); overlays: the volume and banner overlays on top (the
// brightness overlay's scrim would hide them; POST /brightness shows it).
// False in Degraded or when the gallery is not built.
bool gallery(bool overlays);
// Deletes the native screen (a Degraded page is up).
void leave();
Kind current();

}  // namespace ui::screens
