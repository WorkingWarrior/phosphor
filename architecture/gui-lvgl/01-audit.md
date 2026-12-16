# 01 · Audit of the current presentation subsystem

Base commit `d49e57c` (`main`, 2026-12-03). Method: reading the code, include graph per file (`grep '#include'`),
symbol search. Nothing was built, flashed or measured for this audit; the size and RAM figures quoted below come from
the earlier audit's build (`audit/after/summary.txt`, `audit/after/size-components.text`).

Labels: **[CODE]** traced in the source · **[AUDIT]** taken from `audit/AUDYT-phosphor-idf.md` / `audit/after/` ·
**[HYPOTHESIS]** not reproduced.

Paths are relative to `firmware/src/boards/touch349/` unless they start with `firmware/`, `core/` or `hw/`
(`core/` = `firmware/src/core/`, `hw/` = `firmware/src/hw/`).

---

## 1. What the device shows today

One board model, Waveshare ESP32-S3-Touch-LCD-3.49, revisions V1 and V2, detected at boot from the panel TE pin
(`Touch349Board::detectRevision`). The panel is a 172x640 portrait AXS15231B on QSPI, used as a 640x172 landscape strip.

| Surface | Entry | Drawn by | Themes |
|---|---|---|---|
| 15 ring pages: clock, radio, weather, timer, focus (study), hourglass, fish tank, snow, fireplace, lighthouse, ship (wave), lava, tools, play, settings | `Gadget.cpp` `PAGES[]` | `Gadget_Render` and the page modules | 4 (VFD, C64, Amiga, 2600) |
| 8 apps: level, coin, breathe, score, lamp; games Lighthouse Keeper (`GameFener`), 21 (`GameBlackjack`), Runner (`GameRunner`) | `Apps.cpp` `TOOLS[]`, `PLAY[]` | each app's `draw` | 4 (games and tools branch per theme) |
| System pages: info, message (`POST /text`), pushed image (`POST /image`), Wi-Fi setup with QR, notices (boot, OTA, Wi-Fi reset), brightness overlay | `Touch349Ui.cpp` | U8g2 into a 1-bit buffer, expanded to RGB565 | none (fixed Helvetica look) |
| Overlays on ring pages: volume bar, first-visit hint and low-battery banner, C64 border, radio C64 border pulse | `Gadget_Render` tail | `vfd::` kit, `theme::decorate`, `ClockFaces_Banner`, `RadioFaces_Border` | 4 |
| Power transitions: CRT collapse and unfold | `Touch349Board::collapse/unfold` | board, on full frames | none |

Mode enum (`core/state.h:13`): `Clock, Info, Message, Image, Aquarium, AquariumNight, Radio, Weather, Timer, Snow, Fire,
Sea, Study, Wave, Lava, Hourglass, Settings, Tools, Play, App`. `MODE_NAMES` in `core/net.cpp:165` is the public
`/status` and `/page` vocabulary.

## 2. Execution model today

- **One UI task.** `app_main` runs `setup()` then `loop()` forever in the main task (8 KB stack, core 1,
  `sdkconfig.defaults`). The loop holds `http::lock()` while it works and releases it only around
  `ulTaskNotifyTake`, so HTTP handlers (server task) never run concurrently with drawing [CODE `main/main.cpp`,
  `core/HttpServer.h`].
- **Redraw policy.** `state.dirty`, a per-page frame period `Gadget_FrameMs()` (50 ms for scenes, 500 ms clock, 1000 ms
  settings, etc.) and a once-a-second tick for Clock/Info. Every redraw repaints the full 640x172 canvas and pushes
  the full frame [CODE `main.cpp loop()`, `Gadget.cpp frameMsBase`].
- **Push.** `Touch349Board::push` rotates the landscape canvas into two 32-row DMA chunks (internal RAM,
  `MALLOC_CAP_DMA`, 2 x 11 KB) and alternates them so rotation overlaps the transfer; a frame is always sent whole from
  native row 0 [CODE].
- **Wake-ups.** Touch via the TCA9554 interrupt (V2) or 30 ms polling (V1), buttons via GPIO ISR, HTTP via
  `Board_WakeLoop()`. Idle wait is at most 50 ms (`LOOP_IDLE_MS`) [CODE `Touch349Board.cpp`].
- **Other tasks (core 0):** `radio` (prio 3), `radio_net` (prio 4), `motion` (prio 2), `weather`, `iplookup`,
  `update_check` (prio 1), `portal_dns`. All UI reads of their state go through getters on `volatile`/`std::atomic`
  data or a mutex (`Radio_Title`) [CODE `Radio.cpp`, `Motion.cpp`].
- **Blocking inside the UI loop:** `fadeBacklight` (10 ms steps, 60-400 ms), `collapse`/`unfold` (about 10 frames at a
  21 ms floor, plus fades), `vTaskDelay(1500)` after the Wi-Fi reset notice, synchronous `waitFlush` with a 500 ms
  timeout [CODE]. Audio is not affected because it runs on core 0, but input and HTTP stall meanwhile.

## 3. Graphics buffers today

| Buffer | Size | Memory | Owner / lifetime | Use |
|---|---|---|---|---|
| `canvas_` | 640x172x2 = 220 160 B | PSRAM | `Touch349Board`, forever | the frame every page draws into; also `vfd::canvas()` (global alias set by `Gadget_Begin`) |
| `scratch_` | 220 160 B | PSRAM | board, forever | copy of the frame with the brightness overlay |
| `anim_` | 220 160 B | PSRAM | board, forever | CRT collapse/unfold frames |
| `dma_[2]` | 2 x 11 008 B | internal, DMA | board, forever | rotated chunks in flight |
| `U8g2Canvas::buf_` | 80x22 tiles x 8 = 14 080 B | PSRAM | board, forever | U8g2 1-bit page buffer |
| `px::buf` | 320x86 = 27 520 B | PSRAM (fallback internal) | `Px.cpp`, forever | indexed scene buffer, presented 2x2 through the theme palette |
| RetroScene `bg` | 220 160 B | PSRAM | `RetroScene.cpp`, first use, forever | decoded theme picture |
| RetroSprite cache | 8 slots | PSRAM | `RetroScene.cpp` | decoded small pictures |
| `state.image` | 220 160 B | PSRAM | `core/net.cpp`, forever | pushed image |
| `sky[34][100]` (`Gadget.cpp:522`), scene particle arrays (`Snowglobe flakes` 8.4 KB, `gfl`, `Seaside rain`, `RadioFace poses`, ...) | ~40 KB in total | **internal .bss** | static, forever, whatever page is shown | per-page animation state [AUDIT `audit/after/bss-top.txt`] |

Five full-frame PSRAM buffers (about 1.1 MB) exist permanently; three of them (`scratch_`, `anim_`, U8g2) serve only
the overlay, the transitions and four system pages. Per-page state sits in internal RAM even when its page is not shown
(`.bss` of `libmain.a` is 71 KB [AUDIT]).

## 4. Component audit

Verdict vocabulary: **keep** (unchanged), **move** (same code, new place), **split**, **replace by LVGL**,
**rewrite** (same behaviour, new code), **remove**.

### 4.1 Board, HAL, input, power

| Component | Real responsibility today | Verdict |
|---|---|---|
| `core/Board.h` `Board` | Mixes hardware (`now`, `setTime`, `readSensors`, brightness, display on/off, speaker) with presentation (`render`, `showSetup`, `showNotice`, `snapshot`, `frameIntervalMs`), the app loop contract (`tick`, `idleMs`, `sleepIfDue`), the HTTP command bus (`command`) and settings (`settingsPage`, `settingsText`, `applySettings`) | **split**: hardware part becomes the HAL facade; render/notice/setup/snapshot go to the UI; `command`/settings go to the app API used by `core/net.cpp` |
| `Touch349Board.cpp` panel init, revision detect, QSPI bus, `push`, `waitFlush`, `onFlushDone` | Correct `esp_lcd` backend with double-buffered DMA rotation and flush timeout | **keep** the code, **move** to HAL display driver; `push` becomes the LVGL flush back end |
| `Touch349Board.cpp` backlight (LEDC, active low, `BRIGHTNESS_MIN_PCT 45`, `fadeBacklight`, `setDim`, levels) | Hardware plus policy (levels, dim arbitration, NVS `rlcd/bright`) | **split**: PWM and fade to HAL (fade made non-blocking: `ledc_set_fade_with_time`), level stepping and dim arbitration to a system service, NVS key unchanged |
| `Touch349Board.cpp` expander (TCA9554 latch, amp, BL enable, IRQ clear), RTC, ADC | Hardware | **move** to HAL |
| `readTouch`, `touchWanted`, `exioIsr`, `pollInput` | Touch transport and IRQ gating | **move** to HAL (raw points + "worth reading" flag) |
| `trackGesture` (50 px / 34 px swipe, 6/5 dominance, 700 ms hold, < 20 px move, touch-down hook) | Product gesture semantics | **split**: thresholds and classification to a pure, host-tested module; delivery through the LVGL pointer input device |
| `checkButtons` (PWR tap/hold 3 s, BOOT tap/hold 5 s, debouncing, alarm-stop priority) | Input plus system actions | **split**: debouncing to HAL, actions to the system service |
| `sleepIfDue` | Night light sleep orchestration: display off, Motion/Net sleep, GPIO wake, 30 s steps, `Gadget_MaySleep` | **move** to a power service; UI only reports inactivity and `MaySleep` inputs |
| `collapse`, `unfold`, `drawSqueeze`, `drawLine`, `mix565` | CRT power transition effect, inside the board class | **move** to UI effects (full-frame transition on the LVGL frame buffer, pushed through the HAL) |
| `drawLevelOverlay` (`Touch349Ui.cpp`) | Brightness overlay composited on a copy, U8g2 layers | **replace by LVGL**: a widget on `lv_layer_top()`; `scratch_` removed |
| `show()` / `shown_` / `snapshot()` | Frame selection for overlay, transition, `/screen` | **rewrite**: `/screen` copies the LVGL frame buffer |
| `hw/` (`i2c_bsp`, `i2c_equipment`, `adc_bsp`) | Clean leaf [AUDIT] | **keep** (becomes part of HAL) |
| `ExternLib/axs15231b`, `ExternLib/touch` | Vendored panel/touch driver. The application never calls `esp_lcd_touch_*` (touch is read by hand in `readTouch`); `ExternLib/touch` is compiled only because the vendored driver includes it | **keep**; trimming the vendored touch glue is optional and out of scope |

### 4.2 Drawing kits and fonts

| Component | Real responsibility today | Verdict |
|---|---|---|
| `gadget/Vfd.h/.cpp` (`vfd::`) | Global mutable palette (`BG`, `LIT`, `HOT`...), global style (font, ghosts, glow, dots), clip box, rect/frame, dot-matrix text with UTF-8 and synthesised Turkish/Polish accents, 7-segment digits with chamfers, ASCII sprites, all into one global canvas | **split**: palette and style become theme data; `rect/frame/clip` **replace by LVGL**; dot-matrix text, accent synthesis and `seg()` **move** into a custom LVGL font (`get_glyph_dsc/get_glyph_bitmap`) and two custom widgets (dot-matrix label, 7-segment display); ASCII sprites become build-time image descriptors |
| `gadget/VfdFont.h` | 5x7 font data | **keep** data, used by the custom font |
| `gadget/ThemeFonts.h/.cpp` (generated by `design/themes/export_fonts.py`) | 8x8 C64-style and Amiga-style fonts as `vfd::Font` | **keep** data, **rewrite** wrapper as `lv_font_t` (same generator, new output template) |
| `gadget/Px.h/.cpp` (`px::`) | 320x86 indexed buffer, primitives, ordered dither gradient, scene palette, per-theme palette mapping with checker dither and machine pixel blocks, `present()` 2x2 into the canvas, `overlay()` | **keep** buffer, primitives and palette mapping as a shared effect; **rewrite** `present()/overlay()` as the draw callback of a custom "pixel surface" widget; `px::Theme` selection comes from theme data |
| `U8g2Canvas.h/.cpp`, `components/u8g2/`, `u8g2_font_*` | 1-bit rendering for system pages and the overlay; 87 KB flash, 82 KB of it fonts [AUDIT size-components] | **remove** |
| QR: `espressif/qrcode` (setup page) and `components/ricmoo_qrcode` (Settings > Wi-Fi) | Two QR libraries for one job | **replace by LVGL** `lv_qrcode` (one generator); remove both components once unused |

### 4.3 Theme system

| Component | Real responsibility today | Verdict |
|---|---|---|
| `gadget/Theme.h/.cpp` | Theme table (palette roles, `vfd::Style`, scene mode, border), NVS `theme/key`, `natural`, migrations from pre-1.1 keys, `apply()` writes globals, `decorate()` draws the C64 border | **split**: theme definitions become pure data (`ThemeDef`); persistence and migration stay in a settings service (NVS keys unchanged); `apply()` becomes LVGL style initialisation; border becomes a style/decoration of the screen container |
| `theme::current()` branches in 19 files | Each page chooses layout, colours, assets and whole drawing paths by theme id: `GameBlackjack.cpp` (34 references), `GameRunner.cpp` (33), `ToolApps.cpp` (22), `RetroArtTable.h` (15), `Gadget.cpp` (10), `ClockFaces.cpp` (10), `Study.cpp` (8), `Lava.cpp` (6), `RadioFace.cpp` (5), `TimerFaces.cpp`, `RetroScene.cpp`, `Hourglass.cpp` (4 each), `Wave.cpp`, `Rocket.cpp` (3), `WeatherFaces.cpp` (2), `Snowglobe.cpp`, `SettingsUi.cpp`, `MachineDigits.cpp`, `Apps.cpp` (1) [CODE grep] | **rewrite**: replaced by semantic roles, layout variants and effect parameters from the active `ThemeDef` |
| `ClockFaces.cpp` (`ClockFaces_Draw`, `RadioFaces_Draw`, `RadioFaces_Border`, `ClockFaces_Banner`, `Machine*` helpers), `WeatherFaces.cpp`, `TimerFaces.cpp`, `MachineDigits.cpp`, `Rocket.cpp` | **Separate full-screen renderers for the three machine themes**: the VFD versions of the same screens live in `Gadget.cpp` `drawClock/drawRadio/drawWeather/drawTimer`. Each screen exists twice (VFD and "machine"), and the machine version branches again on Amiga/C64/2600 | **remove** as renderers; their visual elements (chrome block digits, BASIC prompt text, panels, shaded boxes, wash text, temperature styles) become effects/widget variants selected by theme data |
| `RetroScene.h/.cpp`, `RetroArtTable.h` | Per-theme picture per scene from the asset pack, RLE decode to a PSRAM background, effects (snow, flames, beam, ripple, glints) in machine pixels, sprite cache, "world" backdrop | **keep** algorithms; **split** into: asset access (image decoder for the pack's `.img` format), a "retro picture" widget, and scene effects; the table moves into theme data (keyed by scene and theme, read only by the theme layer) |
| `assets/`, `tools/pack_assets.py`, `core/Assets.*` (memory-mapped pack) | Read-only art in its own partition, OTA via `POST /assets` | **keep** the pack format and partition; add an LVGL image decoder (or pre-converted LVGL image descriptors) on top |

### 4.4 Screens and application logic

| Component | Real responsibility today | Verdict |
|---|---|---|
| `gadget/Gadget.cpp` (1553 lines) | Page ring and visibility, first-visit hints (NVS `hints2`), banners, alarm (NVS `al_on/al_h/al_m`, ringing, radio fallback to beeps), egg timer state machine (NVS `egg`), volume overlay and NVS `volume`/`st2`, night dim and low-battery prompt policy, auto page, gesture routing per page, HTTP `/cmd` parser, `/status` JSON for the gadget, **and** the VFD drawing of clock, radio, weather (100x34 sky matrix), timer | **split**: alarm, egg timer, dim policy, auto page → application core; ring, hints, banners, overlays, current page → presentation model; drawing → one screen per page; `/cmd` → app API |
| `gadget/Apps.cpp` | App registry, menu tiles, open/close, gesture/touch routing, speaker pause | **split**: registry and app lifecycle → presentation model; menu → one LVGL screen with tile components |
| `gadget/ToolApps.cpp` | Five tools, each mixing state (`enter/tick`), gesture handling and per-theme drawing (`*Machine` functions) | **split**: tool state/logic → host-testable modules; drawing → one screen per tool styled by theme |
| `GameFener*.cpp` | Game & Watch game; logic and fixed-segment drawing (generated art `GameFenerArt.*` by `tools/fener_lcd.py`) | **split** logic from drawing; drawing stays a dedicated surface (segment masks) inside an LVGL screen |
| `GameBlackjack.cpp` | Rules, dealer AI, knocks, and four themed table renderers (34 theme branches) | **split**: rules → host-testable; table → one screen on a dedicated surface, theme-dependent backdrop/palette from theme data |
| `GameRunner.cpp` + `RunnerSim.h` | `RunnerSim.h` is already logic-only and host-tested (`firmware/test/runner_fair_test.cpp`); `GameRunner.cpp` draws 4 skies/grounds | **keep** `RunnerSim.h`; drawing → dedicated surface, palettes from theme data |
| Ambient scenes `Fishtank`, `Snowglobe`, `Fireplace`, `Seaside`, `Wave`, `Lava`, `Hourglass`, `Study` | Simulation and drawing interleaved, state in static `.bss`, theme variants via `px::Theme` and `RetroScene` | **move** each simulation into its screen's private state (allocated on screen create), drawing stays on the pixel surface; theme variants from theme data |
| `RadioFace.cpp` | Companion slot (dancers, cassette) and five equalizer looks fed by `Radio_Levels/Beat/Vu/Trace` | **rewrite** as a visualizer widget family (one widget, look chosen by a stored preference, NVS key unchanged) |
| `SettingsUi.cpp` | On-device settings page: item list, value stepping, city lookup task (`iplookup`), theme change, Wi-Fi QR, help pages | **split**: item model and actions → presentation model (host-testable); screen → one LVGL screen; lookup task stays a service |
| `Forecast.cpp`, `Weather.cpp` | Forecast layout / weather fetch task | `Weather.cpp` **move** to application core (already UI-free); forecast drawing → weather screen |
| `Touch349Ui.cpp` | System pages with U8g2: info, message (auto-fit wrap over 5 Helvetica sizes), setup with QR, notice, brightness overlay; `drawClockPage` is **dead code** because `Gadget_Draws(Mode::Clock)` is true and `render()` returns first [CODE `Touch349Ui.cpp:257-262`, `Gadget.cpp:1091`] | **rewrite** as LVGL screens; delete `drawClockPage` |

### 4.5 Services already independent of the UI

`Radio.cpp`/`RadioStream.cpp`/`RadioDec.cpp` (no UI includes; spectrum, beat, VU, trace exported as copies),
`Motion.cpp`, `Weather.cpp`, `Settings.cpp`, `Lang*.cpp`, `RunnerSim.h`, `core/*` except `net.cpp`'s use of `state` and
`board()` [CODE include graph]. They live under `boards/touch349/gadget/` for historical reasons and mix hardware with
logic in two places: `Radio.cpp` (ES8311 codec, I2S pins and amplifier callback next to the stream state machine) and
`Motion.cpp` (QMI8658 register access next to the knock detector). **Verdict:** move to the application core; split
the codec/I2S and IMU register access into HAL drivers.

## 5. Boundary violations (current → target)

| # | Violation | Evidence | Target rule broken |
|---|---|---|---|
| V-01 | Whole-screen renderers per theme | `ClockFaces.cpp`, `WeatherFaces.cpp`, `TimerFaces.cpp`, VFD branches in `Gadget.cpp drawClock/drawRadio/drawWeather/drawTimer` | one screen implementation per function |
| V-02 | Screens and games switch on theme ids | 19 files, 167 matching lines (section 4.3) | screens use semantic roles only |
| V-03 | Application logic inside the presentation hub | alarm, egg timer, dimming, auto page, NVS writes in `Gadget.cpp` | application core has no presentation dependency |
| V-04 | Hardware class owns presentation | `Board::render/showSetup/showNotice/snapshot`, `Touch349Board::collapse/unfold/drawLevelOverlay` | HAL knows nothing about screens |
| V-05 | Presentation reaches into hardware policy | `ToolApps.cpp` lamp calls `board().setBrightness` directly; `Gadget.cpp dimTick` calls `board().setDim` | UI talks to services through contracts |
| V-06 | Global mutable drawing state | `vfd::BG/LIT/...`, `vfd::canvas()`, `px::buf`, `theme::apply()` writing globals | explicit ownership, themes as immutable data |
| V-07 | Implicit sensor demand by drawing | `Motion_Gravity/TakeKnock` calls from draw code set the IMU rate (`Motion.cpp` "want" timestamps) | lifecycle-declared resource needs |
| V-08 | Core depends on UI state | `core/net.cpp` writes `state.mode/message/image/dirty`, reads `board().render`-related members | HTTP layer posts commands to the app API |
| V-09 | Mixed service and driver | `Radio.cpp` (codec+I2S+stream), `Motion.cpp` (registers+detector) | HAL boundary |
| V-10 | Per-page state in internal RAM for the whole uptime | `.bss` arrays listed in section 3 | controlled lifecycle, PSRAM for non-DMA bulk |
| V-11 | Blocking in the UI context | `fadeBacklight`, `collapse/unfold`, `vTaskDelay(1500)` in `checkButtons` | GUI never blocks; effects are animations |
| V-12 | Two QR libraries, two text systems (U8g2, `vfd::text`), three digit renderers (`vfd::seg`, `MachineDigits`, `ClockFaces bigTime/atariTime`) | section 4.2/4.3 | shared effects, no duplication |

## 6. Technical debt relevant to the migration

- **No visual baseline.** There is no stored reference capture per page and theme except `media/` and
  `design/themes/png` for marketing. `GET /screen` makes capture scriptable on hardware.
- **No audio continuity metric.** The radio logs stalls (`STALL_RECONNECT_MS 9000`) but counts no I2S underruns or ring
  buffer minimum fill [CODE `Radio.cpp`]. "GUI does not disturb audio" cannot be verified without adding them.
- **No CPU/frame timing instrumentation** beyond FreeRTOS run-time stats being enabled
  (`CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS=y`).
- **Gesture behaviour is untested** on the host; it is product behaviour that the migration must keep.
- **`check_i18n.py`** scans for `T()`/`TCTX()`; new directories must stay in its scan set.
- **Host tests** exist for `Lang`, `RunnerSim`, `weekday`; none for page ring, hints, alarm, egg timer, settings UI.
- **Single-component build** (`firmware/main/CMakeLists.txt` globs all of `src/`): layer rules cannot be enforced by
  CMake visibility today; a script check is the proportionate tool (the earlier audit rejected splitting into IDF
  components as over-engineering).
- **V1 board untested** by the project (README); every hardware gate must state which revision was used.

## 7. What is correct and stays

- The single UI task with `http::lock` serialisation and notification-driven sleep (`main.cpp`).
- The `esp_lcd` panel setup, revision detection, QSPI configuration, double DMA chunk rotation and flush timeout.
- Touch IRQ gating on V2 and the motion-interrupt gating of the IMU.
- The asset pack (partition, format, OTA path) and the generated art pipelines (`design/retro-proto`, `tools/fener_lcd.py`).
- `RunnerSim.h` as the model for logic/draw separation; `Lang` and `check_i18n.py`.
- NVS and settings file formats, the HTTP API.
