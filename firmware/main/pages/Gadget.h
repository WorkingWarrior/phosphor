#pragma once
#include "../../src/model/views.h"
#include "../../src/model/ui_model.h"
#include "../../src/ui/screens/radio_screen.h"
#include "../../src/ui/screens/scene_screen.h"
#include "../../src/ui/screens/weather_screen.h"

// The retro desk gadget on the 3.49 bar (design/retro-proto): its own pages, swiped left/right, each drawn in
// the VFD look: clock + alarm, radio, weather, aquarium, snow globe, countdown and a few ambient scenes.
// Vertical swipes change the volume everywhere. The board feeds it gestures and button presses.

#include <stdint.h>
#include <string>
#include "../../src/core/Board.h"
#include "../../src/hal/i2c_bsp.h"
#include "../../src/app/NightPolicy.h"

using model::Page;  // the page vocabulary (model/ui_model.h)

enum class Gesture { Tap, LongPress, SwipeLeft, SwipeRight, SwipeUp, SwipeDown };

void Gadget_Begin(uint16_t *canvas, I2cMasterBus *bus, void (*amp)(bool on));
// Every loop: alarm, timer phases, beeps.
void Gadget_Tick(const DateTime &now);
// Pages the gadget draws itself (into the canvas given to Gadget_Begin).
bool Gadget_Draws(Page m);
// The clock page as a native screen (GUI refactor batch 3a): its view, and the picture behind it (the machine themes'
// scene, drawn into the canvas; nullptr when the theme has none).
void Gadget_ClockView(const DateTime &now, model::ClockView &v);
const uint16_t *Gadget_ClockArt();
void Gadget_TimerView(model::TimerView &v);
// The timer's legacy picture and rocket in the canvas. fresh: the canvas may hold something else (redraw it);
// changed: set when the pixels changed.
const uint16_t *Gadget_TimerArt(bool fresh, bool &changed);
// The weather page shows the next days (a tap on it, for a while): ui::screens::forecast instead of the sky.
bool Gadget_ForecastOn();
void Gadget_WeatherView(model::WeatherView &v);
// The sky under the native page: the VFD's matrix cells, or the machines' picture (redrawn when fresh, on a change, or
// while it moves).
void Gadget_WeatherArt(bool fresh, ui::screens::WeatherArt &art);
// The radio page: its view (this also steps the equalizer's levels, peaks and needles: one call a frame), and what the
// legacy code still makes for it, the Amiga's backdrop (drawn into the canvas when fresh) and the companion's cells.
void Gadget_RadioView(const DateTime &now, model::RadioView &v);
void Gadget_RadioArt(bool fresh, ui::screens::RadioArt &art);
// The ambient scenes (batch 3b): which pages are scenes; what the page shows around the current scene; the raster that draws
// its frame (simulation and drawing, as before) onto the page's surface.
bool Gadget_IsScene(Page m);
void Gadget_SceneView(const DateTime &now, model::SceneView &v);
ui::screens::SceneArt Gadget_SceneArt();
// Time the scenes drew inside LVGL refreshes since the last call (us): content, counted as render, not compose.
uint32_t Gadget_TakeSceneUs();
// What the overlays over a native screen show: the volume while it changes (-1: hidden), the banner line ("" hidden).
void Gadget_Overlays(int &volume, std::string &banner_line);
// Redraw period of the current page, 0 = only when something changes.
uint32_t Gadget_FrameMs(Page m);
// The development gallery (CONFIG_PHOSPHOR_UI_GALLERY): 0 off, 1 on, 2 with the overlays. Always 0 without it.
int Gadget_Gallery();
void Gadget_Gesture(Gesture g, int x, int y);
// A finger just touched down (before any gesture is known). True = an open app (a game) acts on it right now: the board
// then sends no tap, swipe or vertical swipe for this touch, only a LongPress if the finger stays.
bool Gadget_TouchDown(int x, int y);
// The pages of the swipe ring, for the settings: index 0..Gadget_PageCount()-1 in ring order (a page without content,
// like Play before it has an app, is not listed). Clock and Settings can never be hidden.
int Gadget_PageCount();
const char *Gadget_PageName(int i);  // in the language of the settings
bool Gadget_PageCanHide(int i);
bool Gadget_PageShown(int i);
void Gadget_PageSetShown(int i, bool shown);  // saved in the settings file ("hide=")
// A back button was pressed; true if the gadget used it (stopping a ringing alarm), then the board ignores it.
bool Gadget_ButtonPressed();
// The gadget's part of the night-sleep decision (NightPolicy.h): settings, window, alarm, timer, radio, study. The board
// adds the USB host and charging, then asks nightSleepBlock() / nightSecondsToEvent().
NightInputs Gadget_NightInputs(const DateTime &now);
// HTTP /cmd: radio (station index | next | stop | toggle), vol (0..100), alarm (HH:MM | on | off), timer (start |
// reset | +N / -N minutes | seconds), sky (preview a Sky index, "n" suffix = night, -1 = the real one). Answers with
// the gadget state as JSON; empty for an unknown command.
std::string Gadget_Command(const std::string &name, const std::string &arg);
