# 02 · Target architecture

Decisions in `architecture/adr/0001-lvgl9-unified-gui.md`. Current state in `01-audit.md` (violations `V-xx` are cited
below). This document fixes the boundaries and contracts; it deliberately leaves widget internals and exact pixel
values to the implementation, where they are verified against reference captures.

## 1. Constraints that shape the design

| Constraint | Source | Consequence |
|---|---|---|
| AXS15231B over QSPI accepts only whole frames written from native row 0 (no RASET, RAMWR at `y_start == 0`, RAMWRC after) | `ExternLib/axs15231b/esp_lcd_axs15231b.c` [CODE] | LVGL `DIRECT` render mode into one full 640x172 buffer; flush pushes the whole frame on the last area |
| Panel is native 172x640 portrait, product is 640x172 landscape | `Touch349Board.cpp` | rotation stays in the push path (`push()` rotates into DMA chunks while the previous chunk transfers); LVGL renders unrotated landscape |
| 8 MB octal PSRAM, ~47 KB free internal RAM at runtime with HTTPS radio | `sdkconfig.defaults`, audit R-01 [AUDIT] | LVGL heap and all frame-sized buffers in PSRAM; only DMA chunks (2 x 11 KB) in internal RAM |
| `SPIRAM_MALLOC_ALWAYSINTERNAL=4096` | `sdkconfig.defaults` | LVGL must not use plain `malloc` (its small objects would land in internal RAM) |
| One UI task, serialised with HTTP handlers by `http::lock` | `main.cpp`, `core/HttpServer.h` | that task is the LVGL context; handlers never call LVGL |
| Audio decode and stream on core 0 (prio 3/4); UI on core 1 | `Radio.cpp`, `RadioStream.cpp` | rendering competes with audio only for PSRAM bandwidth and shared locks; both must be measured |
| Touch IRQ only on V2; no IRQ on release | `Touch349Board::touchWanted` | LVGL pointer device in event mode, read by the loop when the HAL says a read is worthwhile |
| HTTP API and NVS/settings formats are public | `core/net.cpp`, `Settings.h`, `Theme.cpp` | page names (`MODE_NAMES`), `/cmd` vocabulary, NVS namespaces/keys unchanged |
| 640x172 viewed from 50-80 cm; text under 14 px is decoration; touch targets ≥ 48 px | `design/themes/PRODUCT.md` | layout slots and style metrics respect these minimums in every theme |

## 2. Layers and dependency rule

```mermaid
flowchart TD
  main["main/main.cpp<br/>wiring + loop"]
  subgraph UI["ui/ (LVGL context only)"]
    screens["screens/<br/>one per page, app, system page"]
    comps["components/<br/>status, banner, overlays, tiles"]
    theme["theme/<br/>ThemeDef data + LVGL styles"]
    fx["fx/<br/>custom widgets, fonts, pixel surface,<br/>retro pictures, visualizer, transitions"]
    scenes["scenes/<br/>ambient simulations drawing into px surfaces"]
    rt["runtime/<br/>lv_init, display + input adapters,<br/>gesture classifier, tick, heap"]
  end
  model["model/<br/>Presentation Model: navigation, overlays, hints,<br/>views (snapshots), intents, on-device settings menu"]
  app["app/<br/>Application Core: radio, weather, alarm, timers,<br/>settings, display policy, power, game rules, tools"]
  core["core/<br/>net, http, portal, wifi, prefs, assets, OTA, watchdog"]
  hal["hal/<br/>display, touch, buttons, backlight, expander,<br/>RTC, battery, audio codec/I2S, IMU, revision"]
  lvgl[("LVGL 9")]
  idf[("ESP-IDF 6.1")]

  main --> UI & model & app & core & hal
  screens --> comps & theme & fx & scenes & model
  comps --> theme & fx & model
  scenes --> fx & model
  theme --> fx
  rt --> hal
  UI --> lvgl
  model --> app
  app --> core & hal
  core --> hal
  hal --> idf
```

Rules (checked by `tools/check_layers.py`, added in stage 1, run by `build.sh` and CI next to `check_i18n.py`):

| Layer | May include | Must not include |
|---|---|---|
| `hal/` | ESP-IDF, `hal/` | `core/`, `app/`, `model/`, `ui/`, `lvgl.h` |
| `core/` | `hal/`, ESP-IDF | `app/`, `model/`, `ui/`, `lvgl.h` (reaches the app through `core/DeviceApi.h`, an interface implemented in `app/`) |
| `app/` | `core/`, `hal/` (only `hal/*.h` interfaces), `app/` | `model/`, `ui/`, `lvgl.h`, theme names |
| `model/` | `app/` public headers, `app/lang`, `core/Str.h`, std | `ui/`, `lvgl.h`, `hal/`, ESP-IDF driver headers |
| `ui/runtime/` | `lvgl.h`, `hal/display.h`, `hal/touch.h`, `model/` | `app/` internals |
| `ui/` other | `lvgl.h`, `model/`, `ui/` | `hal/`, `app/` internals, `core/` except `Assets.h` and `Str.h` |
| screens, components | theme roles and layout slots | `theme::Id`, theme keys, `if (theme == ...)` |

Pure layers (`model/`, `app/` logic, `ui/runtime/gesture`) compile on the host with `g++` like the existing tests.

## 3. Directory layout

The firmware stays one ESP-IDF component (`firmware/main/CMakeLists.txt` globs `src/`); directories carry the
boundaries and the layer script enforces them. LVGL comes from the registry; no `esp_lvgl_port`.

```
firmware/
  main/
    main.cpp                    setup/loop wiring only
    idf_component.yml           + lvgl/lvgl: "~9.6.0" (pinned in dependencies.lock)
  components/
    ricmoo_qrcode/              removed in stage 5 (lv_qrcode)
    u8g2/                       removed in stage 5
  sdkconfig.defaults            + CONFIG_LV_* (LVGL is configured through Kconfig, the repository's convention)
  src/
    core/                       unchanged role; net.cpp loses `state`/`board()` UI use, gains DeviceApi
      DeviceApi.h               interface: status JSON members, command, page by name, message, image, settings
    hal/
      board.h/.cpp              pins, revision detection (V1/V2), init order
      display.h/.cpp            AXS15231B panel, QSPI bus, push_frame (rotation + 2 DMA chunks), flush timeout
      ExternLib/axs15231b/...   moved unchanged
      touch.h/.cpp              AXS15231B touch read, IRQ gating (wanted())
      buttons.h/.cpp            PWR/BOOT sampling and debouncing, ISR wake
      backlight.h/.cpp          LEDC, active low, hardware fade, minimum 45 %
      expander.h/.cpp           TCA9554: power latch, amp, BL enable, IRQ clear (mutex)
      rtc.h, battery.h          from hw/i2c_equipment, hw/adc_bsp
      audio_codec.h/.cpp        ES8311 + I2S setup split out of Radio.cpp
      imu.h/.cpp                QMI8658 registers split out of Motion.cpp
      i2c_bsp.*                 from hw/
    app/
      radio/                    Radio.cpp (stream state machine, beeps, spectrum, beat, VU, trace), RadioStream, RadioDec
      motion/                   knock/shake/gravity detector, demand API
      weather/                  Weather.cpp, Forecast data
      settings/                 Settings.cpp, Stations.h, SettingsPage.cpp, theme persistence (NVS "theme")
      lang/                     Lang*.cpp
      alarm.*  egg_timer.*  study_timer.*          from Gadget.cpp / Study.cpp
      display_policy.*          brightness levels, BOOT stepping, night dim, low-battery dim, display on/off request
      power.*                   night light-sleep orchestration (from Touch349Board::sleepIfDue)
      games/                    runner_sim.h (RunnerSim.h), blackjack_rules.*, fener_rules.*
      tools/                    level, coin, breathe, score, lamp state machines
      device_api.cpp            implements core/DeviceApi.h (/cmd, /status extras, settings)
    model/
      ui_model.h/.cpp           current page, ring and visibility, home, app lifecycle, overlays, hints, banners,
                                auto page, revision counter
      views.h/.cpp              ClockView, RadioView, WeatherView, TimerView, ... built from app state
      intents.h/.cpp            semantic user intents -> app calls / navigation
      settings_menu.h/.cpp      on-device settings items and value stepping (from SettingsUi.cpp, no drawing)
      format.h/.cpp             time, date, durations, temperatures as text (uses T())
    ui/
      runtime/                  ui.h (begin, update, next_wake_ms), display adapter, input adapter,
                                gesture.h/.cpp (pure), lv tick, PSRAM allocator, frame-buffer snapshot
      theme/                    theme_def.h (types), themes/vfd.cpp c64.cpp amiga.cpp atari.cpp (data only),
                                styles.cpp (ThemeDef -> lv_style_t), retro_art.cpp (table from RetroArtTable.h)
      fx/                       dot_font.* (5x7 + accent synthesis as lv_font_t), bitmap8_font.* (C64/Amiga 8x8),
                                dot_label.* (ghost cells, halo, dot pitch), seg7.* (7-segment, chamfers, ghosts,
                                block-digit variants), dot_matrix.* (sky matrix, LED grids), pixel_surface.* (px buffer,
                                palette modes, checker dither, machine pixel blocks, 2x nearest), pack_image.*
                                (asset-pack .img decoder / LVGL image source), retro_picture.*, visualizer.*
                                (equalizer looks, dancers, cassette), crt_transition.*, sprites (generated descriptors)
      components/               status (battery, Wi-Fi), battery_badge, volume_overlay, banner, brightness_overlay,
                                tile, value_stepper, qr (lv_qrcode wrapper)
      scenes/                   fishtank, snowglobe, fireplace, seaside, wave, lava, hourglass, study_room, sky
                                (simulation + drawing into a pixel surface; state owned by the scene object)
      screens/                  clock, radio, weather, timer, study, hourglass, aquarium, snow, fire, sea, wave, lava,
                                menu (tools/play), settings, level, coin, breathe, score, lamp, fener, blackjack,
                                runner, info, message, image, setup, notice
  test/                         existing tests + model, gesture, alarm, egg timer, settings menu, theme tables,
                                format; optional LVGL host snapshot harness (stage 2)
tools/
  check_layers.py               include-direction check (new)
  export_fonts.py               (design/themes) gains an lv_font_t output template
```

`firmware/src/boards/touch349/` disappears by the end of stage 5; nothing of it survives under its old name.

## 4. Contracts

The sketches fix shape and ownership, not final names.

### 4.1 HAL (`hal/`)

```cpp
namespace hal::display {
constexpr int W = 640, H = 172;                       // landscape, as the product sees it
esp_err_t begin();                                    // panel, bus, revision detection, DMA chunks
// Rotates and sends a whole landscape RGB565 frame. Blocking; returns when the last chunk is done or false on a
// flush timeout (the existing 500 ms / restart-after-2 policy is kept). The source is only read; it is never handed
// to DMA (only the two internal DMA chunks are).
bool push_frame(const uint16_t *landscape);
void set_panel_on(bool on);                           // display on/off command, not the backlight
board::Revision revision();                           // V1 / V2 (+ TE edge count for /status)
}
namespace hal::touch {
bool wanted();                    // V2: a new IRQ edge, finger still down, or latched expander; V1: always
bool read(int &x, int &y);        // landscape coordinates, true while touched
}
namespace hal::backlight {
void set(int pct);                // clamps to the 45 % floor
void fade(int to_pct, int ms);    // LEDC hardware fade, returns at once
}
```

Rules: HAL functions are callable from any task unless the header says otherwise; shared buses are protected inside
HAL (expander mutex exists today). HAL never includes model, UI or theme headers and never decides policy (levels,
dimming, when to sleep).

### 4.2 Application core (`app/`)

Services keep today's thread-safe getter style (`Radio_State()`, `Radio_Levels()`, `Weather_Get()`), which already
copies data out of `volatile`/atomic storage. Two additions:

```cpp
// Every service whose state is visible on screen calls this after a visible change (radio state, title, weather
// fetch, settings applied, alarm fired). It is Board_WakeLoop() today; the loop then rebuilds views.
void app_notify_ui();

// Resource demand is declared by lifecycle, not inferred from draw calls (V-07).
namespace motion { enum class Need { None, Tilt, Knock }; void require(Need n); }  // last caller wins per screen
```

Requested versus actual state stays explicit where hardware or network can disagree: `display_policy` exposes the
requested brightness/dim/on state and the applied one; `radio` exposes `want_on` (requested) and `RadioState`
(actual), as it does now.

`core/DeviceApi.h` replaces the presentation-related members of `Board` for the HTTP layer:

```cpp
struct DeviceApi {
  virtual std::string statusExtra() = 0;                                  // gadget + knock diagnostics
  virtual std::string command(const std::string &name, const std::string &arg) = 0;  // POST /cmd
  virtual bool showPage(const char *name) = 0;                            // POST /page (MODE_NAMES vocabulary)
  virtual void showMessage(std::string text, std::string title, uint32_t ttl_s) = 0;
  virtual uint8_t *imageBuffer() = 0;                                     // POST /image writes, then:
  virtual void showImage() = 0;
  virtual bool snapshot(uint8_t *out) = 0;                                // GET /screen
  virtual const char *settingsPage() = 0; virtual std::string settingsText() = 0;
  virtual bool applySettings(const std::string &body, std::string &err) = 0;
};
```

All `DeviceApi` methods run in the HTTP task while the UI task is parked (`http::lock`). They change model or app
state and call `app_notify_ui()`; they never touch LVGL objects. `snapshot` copies the frame buffer, which the UI task
does not write while parked.

### 4.3 Presentation model (`model/`)

```cpp
enum class Page : uint8_t { /* = today's Mode values, same order, MODE_NAMES stays the public vocabulary */ };

struct UiModel {                    // owned by model/, mutated only in the UI task or under http::lock
  Page page, home;
  AppId app;                        // open app on Page::App
  Overlays overlays;                // volume until, brightness until, banner text + until + prompt flag
  uint32_t rev;                     // bumps on any change that needs a view update
};

// Views are plain snapshots built on demand from app state (no LVGL, no theme).
struct ClockView { int h, m, s; bool h24; Date date; AlarmView alarm; BatteryView battery; std::string update_tag; };
struct RadioView { int station, stations, group, groups; RadioState state; std::string name, genre, title;
                   std::array<std::string, 7> genres; int volume; bool show_volume; };
ClockView clockView();  RadioView radioView();  /* ... one per screen ... */

// Intents: what the user meant, independent of where it was touched or how it is drawn.
enum class Intent { NextPage, PrevPage, VolumeUp, VolumeDown, ToggleAlarm, AlarmHourStep, AlarmMinuteStep,
                    RadioToggle, RadioPickGroup /*arg*/, TimerStartPause, TimerAdd /*arg*/, TimerReset,
                    SceneTap /*x,y*/, SceneHold /*x,y*/, OpenApp /*id*/, CloseApp, SettingsStep /*dir*/, ... };
void dispatch(Intent i, int arg = 0, int x = 0, int y = 0);
```

Global rules that are product behaviour today and move here unchanged: ring order and hiding (`PAGES[]`,
`settings::pageHidden`), auto page over ambient pages, first-visit hints (NVS `gadget/hints2`), low-battery prompt
semantics, "any touch stops a ringing alarm / a finished egg timer", vertical swipe = volume except on Settings,
horizontal swipe closes an app unless the game locks swipes.

### 4.4 UI runtime ↔ screens

```cpp
namespace ui {
void begin();                                   // lv_init, allocator, display + input adapters, theme, first screen
void update(const model::UiModel &m);           // loop: page change -> swap screen; rev change -> screen->update()
uint32_t run();                                 // lv_timer_handler(); returns ms until LVGL needs the loop again
void suspend(); void resume();                  // display off / on (no rendering while off)
}

struct Screen {                                 // one per page/app/system page; plain struct of callbacks
  lv_obj_t *(*create)(const ThemeDef &t);       // builds LVGL objects, allocates private state (PSRAM)
  void (*update)(lv_obj_t *root);               // pulls its view from model/, sets widget values
  // destruction = lv_obj_delete(root); private state is freed in the root's LV_EVENT_DELETE handler
  motion::Need motion;                          // declared sensor demand while shown
  bool full_screen;                             // no border, no banner (lamp)
};
```

Screens use LVGL objects, styles, events, timers and animations directly. There is no Phosphor widget framework on
top: a screen is a function that builds an `lv_obj_t` tree, and custom drawing is an `lv_obj_class_t` in `ui/fx/`.

### 4.5 Theme (`ui/theme/`)

```cpp
struct Palette {                // semantic roles; today's vfd:: roles map 1:1 (bg, ghost, faint, halo, lit, dim,
  lv_color_t surface, ghost, faint, halo, ink, ink_dim, accent, accent_glow, plant;   // hot, hoth, kelp)
};
enum class TextFace : uint8_t { DotMatrix5x7, Bitmap8x8C64, Bitmap8x8Amiga };
enum class DigitFace : uint8_t { Seg7, ChromeBlock, BasicBlock, FlatBlock };        // today: vfd::seg, bigTime,
enum class SecondsMark : uint8_t { EdgeDot, Cursor, None };                          // MachineDigits, atariTime
struct TextStyle { TextFace face; bool ghosts, glow, dots; };
struct ClockLayout { DigitFace digits; lv_area_t time, date, alarm, battery; SecondsMark seconds; bool world_backdrop; };
struct RadioLayout { /* slots for name, dial, presets, visualizer, backdrop picture name */ };
/* ... one layout struct per screen that differs between themes today ... */

struct ThemeDef {
  const char *key, *name;       // "vfd", "VFD" ... (NVS theme/key, /cmd theme)
  Palette pal; TextStyle text;
  struct { uint8_t width; lv_color_t color; } border;   // C64: 6 px, today's theme::decorate
  px::Mode scenes;              // today's px::Theme: Vfd, C64, Amiga, Ega (2600), Natural
  const RetroArtEntry *art; uint8_t art_count;          // today's RetroArtTable.h rows for this theme
  Timing timing;                // blink, cursor (C64 clock 50 ms), banner, transition durations
  const ClockLayout *clock; const RadioLayout *radio; const WeatherLayout *weather; const TimerLayout *timer;
  const GameLook *games;        // per-game backdrop, palette, sprite set names
};
const ThemeDef &active();
```

A theme file is data. Screens read `active().clock->time` and create a `seg7` widget with
`active().clock->digits`; the widget knows how to draw `ChromeBlock`, the screen does not know which theme asked for it.
Adding a theme = one `themes/<key>.cpp`, its assets in the pack, an entry in the theme list; a new visual primitive,
if needed, is added to `ui/fx/` (shared), never to a screen.

## 5. Concurrency, ownership, lifecycle

### 5.1 Execution contexts

| Context | Runs | May touch LVGL |
|---|---|---|
| UI task (main task, core 1, prio 1, 8 KB stack, to be re-measured with LVGL) | `loop()`: app tick, model sync, input, `ui::update`, `lv_timer_handler`, flush/push | **yes, only here** |
| HTTP server task | handlers via `DeviceApi` under `http::lock` (UI parked) | no |
| radio, radio_net, motion, weather, iplookup, update_check (core 0) | services | no; call `app_notify_ui()` |
| ISRs (touch IRQ, buttons, flush done) | wake the loop / give the flush semaphore | no |

### 5.2 Loop

```
loop():
  http::lock(); watchdog feed
  power.sleepIfDue()                          // may light-sleep; display already suspended by then
  Net_Loop(); sensors (5 s)
  app.tick(now)                               // alarm, egg timer, study timer, display policy, auto page inputs
  model.sync()                                // compare service getters, bump rev, hints/banners expiry
  if hal::touch::wanted(): lv_indev_read(touch_indev)      // event-mode pointer device
  buttons -> app.display_policy / model intents
  ui.update(model)                            // screen swap or update
  wait = ui.run()                             // lv_timer_handler: animations, refresh, flush -> push_frame
  wait = min(wait, hal idle hint (30 ms while a finger is down / V1 polling, else 50 ms cap or longer))
  http::unlock(); ulTaskNotifyTake(wait)
```

Idle behaviour must match today: with no animation, no finger and no request, the loop sleeps until the next timer.
LVGL's display refresh timer must not wake the loop when nothing is invalid; stage 1 verifies this on LVGL 9.6 and, if
the refresh timer stays periodic, drives refresh explicitly (`lv_display_delete_refr_timer` + `lv_refr_now` when
invalid areas exist).

### 5.3 Buffers and ownership

| Buffer | Memory | Owner | Lifetime | Notes |
|---|---|---|---|---|
| LVGL frame buffer 640x172 RGB565 (220 160 B) | PSRAM | `ui/runtime` | boot → forever | `DIRECT` mode; read by `push_frame` and by `/screen` while the UI is parked |
| DMA chunks 2 x 11 008 B | internal, `MALLOC_CAP_DMA` | `hal::display` | forever | only memory handed to the SPI DMA; ownership returns on the flush-done ISR |
| LVGL heap (objects, styles, draw buffers for layers, font cache) | PSRAM (custom allocator or TLSF pool allocated in PSRAM) | LVGL | forever; contents per screen | size from stage 2 measurement, start 256 KB |
| Pixel surface buffers (px 320x86 indexed, RGB565 output if cached) | PSRAM | the surface widget | screen lifetime | freed in `LV_EVENT_DELETE` |
| Decoded retro picture (220 160 B) | PSRAM | `fx/retro_picture` cache | one entry, kept across screens (today's behaviour) | released on theme change |
| CRT transition frame (220 160 B) | PSRAM | `fx/crt_transition` | allocated on first transition, kept | replaces `anim_` |
| Pushed image (220 160 B) | PSRAM | `model` (DeviceApi) | boot → forever | LVGL image descriptor points at it (non-owning) |
| Scene simulation state (today's `.bss` arrays, ~40 KB internal) | PSRAM | the scene object (`ui/scenes/`) | first visit → forever (behaviour preserved) | V-10; internal RAM returned to Wi-Fi/TLS |

Removed: `canvas_` (becomes the LVGL frame buffer), `scratch_` (overlay is an LVGL layer), U8g2 buffer.

### 5.4 Lifecycle rules

- A screen is created on entry and deleted on exit (`lv_screen_load_anim(..., auto_del=true)` or explicit delete).
  Everything it allocated is freed in its root's `LV_EVENT_DELETE`. Timers and animations it starts are bound to its
  objects (`lv_timer` deleted in the same handler; `lv_anim` on its objects is deleted with them).
- State that must outlive a screen (alarm, timers, open game's rules state, radio choice, high scores) lives in
  `app/` or `model/`, never in the screen's LVGL objects.
- Scene simulation state (fish, snow, sand, particles) keeps today's behaviour: it survives leaving and re-entering a
  page. It moves from internal `.bss` to a scene object in PSRAM, created on the page's first visit and kept; the
  scene's LVGL objects are still created and deleted with the screen. Freeing a scene's state is a later, measured
  optimisation, not part of this refactor.
- **Theme switch**: `theme::set(id)` persists the key, rebuilds the LVGL styles from the new `ThemeDef`, releases the
  retro-picture cache, deletes the current screen and creates it again. No app or model state is touched, so nothing
  is lost; a heap check after N switches proves no leak.
- **Display off/on**: `display_policy` requests it; the UI runs the collapse transition (non-blocking, timer-driven
  frames pushed with `hal::display::push_frame`, backlight via hardware fade), then `ui::suspend()` stops screen timers
  and rendering. `resume()` invalidates the screen and plays the unfold. No LVGL work happens while the display is off.
- **Night sleep**: `app/power` asks the model whether sleep is allowed (`Gadget_MaySleep` rules), suspends the UI
  first, then Motion/Net, then enters light sleep (existing sequence).

## 6. Themes and specialised effects

### 6.1 Mapping of today's look to shared mechanisms

| Look element | Today | Target mechanism |
|---|---|---|
| VFD dot-matrix text with unlit ghost cells and 1 px halo, upper-casing, Turkish/Polish accent synthesis | `vfd::text` | `fx/dot_font` (an `lv_font_t` with `get_glyph_dsc/get_glyph_bitmap`, one instance per pitch) + `fx/dot_label` (ghost and halo passes, cached render) |
| C64-style and Amiga-style 8x8 fonts with lower case and Turkish glyphs | `ThemeFonts.h`, `ClockFaces.cpp label()` | `fx/bitmap8_font` (`lv_font_t`, scaled), generated by `export_fonts.py`; shadow as a second label or a style |
| 7-segment digits with chamfers and ghost 8s | `vfd::seg` | `fx/seg7`, `DigitFace::Seg7` |
| Amiga chrome block digits with copper gradient and drop shadow; C64 BASIC block digits; 2600 flat block digits | `ClockFaces bigTime/atariTime`, `MachineDigits_Draw` | `fx/seg7` variants `ChromeBlock`, `BasicBlock`, `FlatBlock` (one widget, three draw paths, no screen knows the theme) |
| Weather sky as a 100x34 dot matrix; hourglass LED grid | `Gadget.cpp drawSky`, `Hourglass.cpp` | `fx/dot_matrix` (grid of RGB565 cells, pitch, dot size) |
| Pixel scenes at 320x86 with palette per machine (EGA checker dither, C64 double-wide pixels, 2600 4x2 blocks, Amiga 12-bit) | `Px.cpp present()/overlay()` | `fx/pixel_surface` (same algorithms, draw callback of a widget); mode from `ThemeDef::scenes` |
| Machine pictures from the asset pack with effects (snow, flames, beam, ripple, glints) | `RetroScene.cpp` | `fx/pack_image` + `fx/retro_picture`; effects stay in `ui/scenes/` drawing on a pixel surface over the picture |
| C64 border, radio border pulse | `theme::decorate`, `RadioFaces_Border` | border = style of the screen container; pulse = animation on that style driven by the radio view |
| Banner, volume bar, brightness overlay | `ClockFaces_Banner`, `drawVolumeBar`, `drawLevelOverlay` | `components/` on `lv_layer_top()` with theme styles |
| Equalizer looks, dancers, cassette | `RadioFace.cpp` | `fx/visualizer` (one widget, look index from NVS as today) |
| Game & Watch segments | `GameFenerArt.*` masks | dedicated surface widget in the fener screen (masks unchanged) |
| CRT collapse/unfold | `Touch349Board::collapse/unfold` | `fx/crt_transition` |

### 6.2 Dedicated render surfaces

Games, scenes and visualizers may rasterise themselves, under three conditions: the surface is an LVGL object inside a
screen (so overlays, banners and transitions compose over it), it draws only in the UI task in its draw callback or
timer, and its buffers belong to the object (freed on delete). The pixel surface's extra copy into the LVGL frame
buffer is measured in stage 2; if it is too costly, the surface renders straight into the draw layer's buffer for
the opaque full-screen case (one implementation in `fx/pixel_surface`, not per scene).

### 6.3 What a theme may and may not do

May: palette, fonts, metrics, layout slots and variants, decoration, timing, picture and sprite names, scene palette
mode, effect parameters. May not: contain code paths, call services, change interaction semantics, add or remove
functionality, or require a screen change.

## 7. LVGL configuration (starting point, tuned in stage 2)

- `lvgl/lvgl ~9.6.0` from the Espressif registry, pinned by `dependencies.lock`. Configuration through Kconfig
  (`CONFIG_LV_*` in `sdkconfig.defaults`), not a hand-written `lv_conf.h`.
- `LV_COLOR_DEPTH 16`; `LV_USE_OS LV_OS_NONE` (single context); tick via `lv_tick_set_cb` on `esp_timer_get_time()`
  (no periodic tick timer).
- Memory: custom `lv_malloc_core/lv_realloc_core/lv_free_core` on `heap_caps_*(MALLOC_CAP_SPIRAM)` or the built-in
  TLSF with its pool allocated once in PSRAM; `LV_MEM_SIZE` sized from measurement.
- Display: `LV_DISPLAY_RENDER_MODE_DIRECT`, one buffer, flush callback pushes on `lv_display_flush_is_last()`.
- Input: one pointer device in `LV_INDEV_MODE_EVENT`; long-press time 700 ms; LVGL scrolling disabled on ring pages
  (horizontal swipes belong to page navigation).
- Widgets: only those used (label, image, obj, canvas if used, qrcode); built-in fonts off except one fallback if a
  system screen needs it (decision D-1 in `03-migration-roadmap.md`: system pages use the theme fonts, so none is expected).
- Development builds: `LV_USE_ASSERT_*`, `LV_USE_LOG` to `esp_log`, `LV_USE_SYSMON`/perf monitor behind a Kconfig
  switch; release builds without them.

## 8. Rejected implementation options

- `esp_lvgl_port`: second task and lock, periodic tick, its own rotation and touch glue; conflicts with the single-context
  invariant and the existing loop (ADR decision 7).
- LVGL partial render with small internal buffers: the panel cannot take partial windows over QSPI (section 1).
- LVGL software rotation (`LV_DISPLAY_ROTATION_90`): the existing push already rotates while DMA runs, for free.
- Per-theme screen subclasses or a widget inheritance tree: explicitly what this refactor removes.
- Mirroring the model into `lv_subject` observers: adds a binding layer; screens pull views on `rev` change instead.
