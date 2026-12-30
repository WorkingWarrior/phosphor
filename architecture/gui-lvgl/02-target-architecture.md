# 02 · Target architecture

Decisions in `architecture/adr/0001-lvgl9-unified-gui.md`. Current state in `01-audit.md` (violations `V-xx` are cited
below). This document fixes the boundaries and contracts; it deliberately leaves widget internals and exact pixel
values to the implementation, where they are reviewed against reference captures for theme character.

## 1. Constraints that shape the design

| Constraint | Source | Consequence |
|---|---|---|
| The **vendored driver** in QSPI mode sends no RASET and starts a frame with RAMWR only at `y_start == 0` (RAMWRC after), so with it the panel must be written as whole frames from native row 0. Whether the **controller** accepts row windows over QSPI is not established: the AXS15231B datasheet V0.5 documents RASET (2Bh, §3.2.2.8, p. 22) without a QSPI exception on a first reading, and nobody has tested it on this panel | `ExternLib/axs15231b/esp_lcd_axs15231b.c` [CODE]; `AXS15231B_Datasheet_V0.5.pdf` | LVGL `DIRECT` render mode into one full 640x172 buffer; flush pushes the whole frame on the last area. Partial updates are not pursued (ADR 0001) |
| Panel is native 172x640 portrait, product is 640x172 landscape | `Touch349Board.cpp` | rotation stays in the push path (`push()` rotates into DMA chunks while the previous chunk transfers); LVGL renders unrotated landscape |
| 8 MB octal PSRAM, ~47 KB free internal RAM at runtime with HTTPS radio | `sdkconfig.defaults`, audit R-01 [AUDIT] | LVGL heap and all frame-sized buffers in PSRAM; only DMA chunks (2 x 11 KB) in internal RAM |
| `SPIRAM_MALLOC_ALWAYSINTERNAL=4096` | `sdkconfig.defaults` | LVGL must not use plain `malloc` (its small objects would land in internal RAM) |
| One UI task; HTTP handlers are serialised with it by a global `http::lock` today | `main.cpp`, `core/HttpServer.h` | that task is the LVGL context; handlers never call LVGL; the global lock is transitional and replaced by command queues and snapshots (4.4) |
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
| `core/` | `hal/`, ESP-IDF | `app/`, `model/`, `ui/`, `lvgl.h` (reaches the device through `core/DeviceApi.h`, an interface implemented in the composition root `firmware/main/`) |
| `firmware/main/` (composition root) | every layer | — (nothing includes `main/`) |
| `app/` | `core/`, `hal/` (only `hal/*.h` interfaces), `app/` | `model/`, `ui/`, `lvgl.h`, theme names |
| `model/` | `app/` public headers, `app/lang`, `core/Str.h`, std | `ui/`, `lvgl.h`, `hal/`, ESP-IDF driver headers |
| `ui/runtime/` | `lvgl.h`, `hal/display.h`, `hal/touch.h`, `model/` | `app/` internals |
| `ui/ui_cmd.h` | std only (POD command types, queue API without LVGL types) | `lvgl.h` |
| `ui/` other | `lvgl.h`, `model/`, `ui/` | `hal/`, `app/` internals, `core/` except `Assets.h` and `Str.h` |
| screens, components | theme roles and layout slots | `theme::Id`, theme keys, `if (theme == ...)` |

Pure layers (`model/`, `app/` logic, `ui/runtime/gesture`) compile on the host with `g++` like the existing tests.

## 3. Directory layout

The firmware stays one ESP-IDF component (`firmware/main/CMakeLists.txt` globs `src/`); directories carry the
boundaries and the layer script enforces them. LVGL comes from the registry; no `esp_lvgl_port`.

```
firmware/
  main/
    main.cpp                    setup/loop wiring only (composition root)
    device_api.cpp              implements core/DeviceApi.h on top of app/, model/ and the UI command queue
    device_host.cpp             wiring of the device: start-up order, app::display / app::keys / app::PowerHost hosts,
                                ui::screens::Panel, the loop's device steps (built in stage 5)
    model_host.cpp              model::Host table (what model/ needs from core, hal and ui) and the pages' start-up
    scene_host.cpp              scenes::Host table (what ui/scenes needs from app)
    idf_component.yml           + lvgl/lvgl: "~9.6.0" (pinned in dependencies.lock)
  components/
    ricmoo_qrcode/              removed in stage 5 (lv_qrcode)
    u8g2/                       removed in stage 5
  sdkconfig.defaults            + CONFIG_LV_* (LVGL is configured through Kconfig, the repository's convention)
  src/
    core/                       unchanged role; net.cpp loses `state`/`board()` UI use, gains DeviceApi;
                                HttpServer loses the global lock in stage 4
      DeviceApi.h               interface: status, command, page, message, image hand-off, snapshot, settings, assets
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
      power.*                   night light-sleep orchestration and battery cut-off (from Touch349Power.cpp;
                                NightPolicy.h and BatteryGuard.h move unchanged)
      games/                    runner_sim.h (RunnerSim.h), blackjack_rules.*, fener_rules.*
      tools/                    level, coin, breathe, score, lamp state machines
    model/
      ui_model.h/.cpp           current page, ring and visibility, home, app lifecycle, overlays, hints, banners,
                                auto page, revision counter
      views.h/.cpp              ClockView, RadioView, WeatherView, TimerView, ... built from app state
      intents.h/.cpp            semantic user intents -> app calls / navigation
      settings_menu.h/.cpp      on-device settings items and value stepping (from SettingsUi.cpp, no drawing)
      format.h/.cpp             time, date, durations, temperatures as text (uses T())
    ui/
      ui_cmd.h/.cpp             UiCmd types and the bounded command queue (no LVGL types)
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

The sketches fix shape, ownership and threading, not final names.

### 4.1 HAL (`hal/`)

```cpp
namespace hal::display {
constexpr int W = 640, H = 172;                       // landscape, as the product sees it

enum class PushResult : uint8_t {
  Ok,          // every chunk confirmed done by the flush-done ISR: both DMA chunks are free again
  Failed,      // a chunk could not be queued or was not confirmed; the driver recovered (all outstanding
               // transfers confirmed, or the panel IO was torn down and rebuilt): both chunks are free again
  Faulted,     // recovery failed: the display is stopped, no buffer may be touched, the caller escalates
};
struct Revision { bool v2; int te_edges; };           // V1 / V2 (+ TE edge count for /status)
esp_err_t begin(Revision &rev);                       // panel, bus, revision detection, DMA chunks
// Rotates and sends a whole landscape RGB565 frame from native row 0. Blocking, UI task only. The source is only
// read; it is never handed to DMA (only the two internal DMA chunks are).
PushResult push_frame(const uint16_t *landscape);
bool faulted();
}
// Stage 1 as built: no set_panel_on. The panel is never put to sleep (SLPIN/DISPOFF stop the touch controller's
// wake-up on this module); the backlight supply is what switches the screen off (power-management.md).
```

**DMA buffer ownership (fixes F-07 in `01-audit.md`).** A chunk buffer is owned by the CPU or by the driver.
It passes to the driver only when `esp_lcd_panel_draw_bitmap` returns `ESP_OK` for it, and comes back only when the
flush-done callback for that transfer has fired. A per-chunk in-flight flag (set on successful queueing, cleared in
the ISR) makes this explicit; the counting semaphore stays as the wake-up mechanism, not as the ownership record.

- A **wait timeout does not return ownership.** After a timeout, `push_frame` stops queueing, then waits a second,
  longer bound (e.g. 1 s) for the outstanding completions. If they arrive, the frame is reported `Failed` and both
  chunks are free.
- If they do not arrive, the driver is **recovered** before any chunk is touched: `esp_lcd_panel_io_del`, SPI device
  removal and re-creation, panel init (the same sequence as `begin`). Only a successful recovery frees the chunks
  (`Failed`). A failed recovery returns `Faulted`; the UI stops rendering and the system restarts in a controlled way
  after saving diagnostics (log lines, `/diag` counters), as today's "restart after two timeouts" policy does, but
  without ever reusing a chunk that DMA may still read.
- The stale-count drain at the start of today's `push` (`while (xSemaphoreTake(flush_done_, 0) == pdTRUE)`) is removed:
  with explicit ownership there is nothing stale to drop.
- **Error propagation from the vendored driver.** `panel_axs15231b_draw_bitmap` ignores the results of `tx_param` and
  `tx_color` and always returns `ESP_OK` [CODE], and `Touch349Board::push` ignores the result of
  `esp_lcd_panel_draw_bitmap` [CODE]. The vendored function is patched to return the first error (a documented local
  modification at the top of the file), and `push_frame` treats a non-`ESP_OK` result as "not queued" (no in-flight flag,
  no completion expected).
- **The completion can arrive before the queueing call returns.** `esp_lcd` queues the SPI transaction inside
  `draw_bitmap`, and a short transfer can finish (and its ISR run) while the caller is still inside the call or
  preempted right after it. A chunk is therefore marked in flight *before* `draw_bitmap` is called and unmarked when the
  call reports that nothing was queued; marking it after a successful return would let an early completion be counted
  against nothing and free the chunk one transfer too early. [CODE] Implementation (stage 1, `hal/frame_pusher.h`):
  instead of per-chunk flags, transfers are numbered as they are queued and the ISR counts completions (one
  `std::atomic<uint32_t>`, release/acquire); a chunk is free once the completion count reaches its number, which works
  because one SPI device completes in queue order. A completion count above the queued count is treated like a lost
  completion (recovery). Host-tested against a fake panel that completes inside `queue()`, late, too late, never, or
  fails to queue (`firmware/test/frame_pusher_host_test.cpp`).
- **Recovery is not bounded in time on ESP-IDF 6.1** [CODE `components/esp_lcd/src/esp_lcd_panel_io_spi.c`]:
  `panel_io_spi_del` (and every `tx_param`/`tx_color`) first collects all queued SPI transactions with
  `portMAX_DELAY`. If a transaction is truly stuck in the SPI peripheral, `recover()` does not return and the task
  watchdog (5 s, panic with core dump) restarts the board. That is still a controlled stop with diagnostics, and no
  chunk is reused before it; `Faulted` is returned when the rebuild itself fails. Recorded as a deviation in
  `baseline.md`.

```cpp
namespace hal::touch {
bool wanted(bool held);           // V2: a new IRQ edge, finger still down, or latched expander; V1: always
bool active(bool held);           // the loop must keep polling (idle-time bound)
bool read(int &x, int &y);        // landscape coordinates, true while touched
void edgeFromIsr();               // V2: the board's expander-line ISR (the line is shared with the IMU)
}
namespace hal::backlight {
void set(int pct);                // clamps to the 45 % floor
void fade(int to_pct, int ms);    // LEDC hardware fade, returns at once
}
```

Rules: HAL functions state the task they may be called from; shared buses are protected inside HAL (the expander
mutex exists today). HAL never includes model, UI or theme headers and never decides policy (levels, dimming, sleep).

### 4.2 Cross-task communication contract

The only allowed mechanisms between tasks (and between ISRs and tasks). `volatile` is not a synchronisation
mechanism: it does not order other memory accesses, does not make multi-field data consistent, and a plain
read-then-clear on it loses updates. It remains only for memory-mapped registers.

| Kind of data | Mechanism | Rules |
|---|---|---|
| One scalar flag or counter | `std::atomic<T>` with `memory_order_release` on publish and `memory_order_acquire` on read | 32-bit atomics in internal RAM (the build uses `-mdisable-hardware-atomics`; 32-bit ops are an `S32C1I` loop, 64-bit ops are library calls with a lock: not in ISRs, see `core/net.cpp:72`). Events counted, not flagged: a consumer compares counts instead of clearing a bool |
| Small multi-field snapshot written by one task (spectrum, VU, trace, beat, gravity) | sequence lock (writer bumps an atomic counter before and after the copy, reader retries on odd or changed count) or a `portMUX` critical section around a copy of at most ~256 B | one writer; readers get a coherent struct from one getter; no allocation, no logging inside |
| Larger or non-trivial state (settings, weather, update-check result, lookup result, status) | immutable snapshot published by pointer swap under a mutex held only for the swap/copy | readers take a copy (or a `std::shared_ptr<const T>`) and use it outside the lock |
| Commands to an owner task | bounded FreeRTOS queue of small POD messages + `xTaskNotifyGive` to the owner | depth fixed at build time; a full queue is an error returned to the caller (HTTP 503), never a wait without bound |
| Handing a large buffer to another task | ownership token in a command (pointer + who frees it) | exactly one owner at any time; the sender does not touch it after a successful post |
| ISR → task | task notification, counting/binary semaphore, atomic counter | no locks, no allocation, `IRAM_ATTR` |

**A sequence lock must not copy a plain struct.** In the C++ memory model a reader that copies non-atomic fields while
the writer stores them is a data race, which is undefined behaviour even when the reader then detects the change and
retries; the compiler may assume no concurrent write and tear, cache or reorder the reads. A seqlock payload is
therefore made of `std::atomic` fields (relaxed loads and stores, ordered by the sequence counter's acquire/release and
`std::atomic_thread_fence`), or the snapshot uses the `portMUX` copy instead. A seqlock over a `memcpy` of plain data is
not allowed, whatever it costs to avoid.

Existing communication that must change (details and evidence in `01-audit.md` section 5a):

| Id | Today | Change |
|---|---|---|
| F-01 | Radio command: `want_on`, `want_station`, `cmd_pending`, `want_url` as separate `volatile`s; `Radio_State()` composes three of them | command queue to the radio task (play/select/stop/url/volume), `Radio_State()` from one atomic state word |
| F-02 | Radio analysis: `levels[14]`, `trace_out[128]`, `vu_out[2]`, beat fields written element by element | one `RadioAnalysis` struct published by seqlock; one getter |
| F-03 | Motion: `grav[3]`, `raw[3]`, `shake` as separate `volatile`s; `Motion_TakeKnock` reads then clears a `volatile bool` | gravity/shake snapshot by seqlock; knocks as an atomic counter |
| F-04 | Settings read by the weather task (`lat`, `lon`, `fahrenheit`) and written by `settings::apply` (HTTP task) and `setUtcOffset` (weather task) without synchronisation | settings as an immutable snapshot (`std::shared_ptr<const SettingsData>` swapped under a mutex); the zone report is posted to the settings owner (done in PR #1: `core/ZoneMailbox.h`) |
| F-05 | Settings lookup: `look_city`/`look_lat`/`look_lon` written by `iplookup`, published by `volatile Look look` | result struct published with release ordering (or mutex), state as an atomic |
| F-06 | Update check: `newer[24]` written by `update_check`, read as `const char *` by the UI | snapshot copy under a mutex |
| keep | `Weather_Get()` copies under a mutex; `Radio_Title()` under a mutex; Motion demand timestamps are `std::atomic` | already correct |

Services whose state is visible on screen call `app_notify_ui()` (a task notification to the UI task) after
publishing a change. The UI never waits on a service.

### 4.3 Application core (`app/`)

Services keep thread-safe getters that return coherent copies (section 4.2). Resource demand is declared by lifecycle,
not inferred from draw calls (V-07):

```cpp
namespace motion { enum class Need { None, Tilt, Knock }; void require(Need n); }  // set by the screen on enter/exit
```

Requested versus actual state stays explicit where hardware or network can disagree: `display_policy` exposes the
requested brightness/dim/on state and the applied one; `radio` exposes the requested state and `RadioState` (actual).

`app/` owns its state in the task that runs it: alarm, timers, display policy and the model run in the UI task's loop
(cheap, non-blocking); radio, motion, weather, update check keep their own tasks. Nothing in `app/` includes `model/`
or `ui/`.

### 4.4 HTTP integration without the global lock

`http::lock()` (the loop holds a global lock and parks only while it sleeps, so a request — an upload for many
seconds — can stop the GUI) is **transitional**. It stays through stages 1-3 and is removed in stage 4. The target:

- **The HTTP task never touches LVGL, the model or app state owned by another task.** It talks to them through the
  mechanisms of section 4.2.
- **Commands** (`/page`, `/clock`, `/cmd`, `/text`, `/image`, `/brightness`, `/display`, `/beep`, theme change):
  the handler validates arguments, posts a `UiCmd` to the UI task's queue (depth 16, POD up to ~32 B plus an optional
  owned payload pointer) and returns. A full queue answers `503`.
- **Replies** (for `/cmd`, whose answer is the gadget state as JSON): esp_http_server runs one handler at a time on one
  task, so the HTTP side owns one static reply slot and one binary semaphore. The command carries a generation number;
  the UI task writes the reply into the slot (inside a short critical section, only if the generation still matches)
  and gives the semaphore. The handler waits at most 250 ms, then answers `503` and bumps the generation, so a late
  reply is discarded instead of overwriting anything.
- **A timeout never frees or reuses a buffer the other side may still be using.** The generation check alone is not
  enough: the UI task can pass the check and be in the middle of its copy when the handler times out. Every hand-off
  buffer (the reply slot, the `/screen` snapshot buffer, an `/image` buffer) carries an atomic state:
  `Pending → Copying → Done` on the UI side (each step a compare-and-swap), and the handler's timeout tries
  `Pending → Cancelled`. If that CAS succeeds, the UI task will never touch the buffer and the handler may reuse it;
  if it fails because the state is `Copying`, the handler waits for `Done` (the copy is bounded and never blocks)
  before it answers and before the buffer can be reused. A new command gets the buffer only in `Done` or `Cancelled`.
- **Status** (`/status`, `/diag`): read from a `StatusSnapshot` that the UI task publishes when it changes
  (mutex held for the memcpy only). No round trip to the UI task.
- **Large data with ownership hand-off**:
  - `/image`: two PSRAM image buffers. The handler writes into the one it owns, posts `ShowImage(buffer)`, and gets the
    previously shown one back as its own when the UI task has switched (atomic owner flag). No free buffer → `503`.
  - `/screen`: the handler owns its snapshot buffer, posts `Snapshot(buffer)`, waits for completion (500 ms bound). The
    UI task copies at a frame boundary (between `lv_timer_handler` runs, never during rendering). Semantics in 4.6.
  - `/text`: the text is copied into a heap payload owned by the command; the receiver frees it.
  - `/api/settings`: parsed and validated in the HTTP task into a new `SettingsData`, written to LittleFS in the HTTP
    task (flash writes must not run in the UI task), published as the new snapshot, then `SettingsChanged(version)` is
    posted to the UI task.
- **OTA** (`/update`): runs entirely in the HTTP task; progress is published through the status snapshot and a
  `UpdateState` command; the GUI keeps rendering. Flash writes stall the caches of both cores while they run; this is a
  hardware property that exists today and is measured, not designed away.
- **Asset pack replacement** (`/assets`): before `assets::writeBegin()` unmaps the pack, the handler posts
  `ReleaseAssets` and waits (1 s bound) for the UI task's acknowledgement: the UI shows the update notice, deletes every
  object that references pack data, drops LVGL image cache entries for pack sources and frees decoded pictures. Only
  then is the pack unmapped and written. No acknowledgement → `503`, nothing is unmapped. The device restarts after a
  successful write, as today.
- **Captive portal** (setup mode) keeps its own server; the same rules apply to it.

### 4.5 `DeviceApi` and the composition root

`core/DeviceApi.h` is the interface through which the HTTP layer reaches the device's functions. It replaces the
presentation-related members of `Board`. **It is implemented in the composition root**, `firmware/main/device_api.cpp`,
next to `main.cpp`, because it integrates the application core, the presentation model and the UI command queue; `app/`
cannot implement it without depending on `model/` and `ui/`.

```cpp
struct DeviceApi {                                    // all methods run in the HTTP task
  virtual std::string status() = 0;                   // from StatusSnapshot, no UI round trip
  virtual ApiResult command(const std::string &name, const std::string &arg, std::string &reply) = 0; // POST /cmd
  virtual ApiResult showPage(const char *name) = 0;   // POST /page (MODE_NAMES vocabulary)
  virtual ApiResult showMessage(std::string text, std::string title, uint32_t ttl_s) = 0;
  virtual uint8_t *acquireImageBuffer() = 0;          // nullptr = busy (503)
  virtual ApiResult showImage(uint8_t *buffer) = 0;   // hands the buffer over
  virtual ApiResult snapshot(uint8_t *out) = 0;       // GET /screen, semantics in 4.6
  virtual const char *settingsPage() = 0; virtual std::string settingsText() = 0;
  virtual ApiResult applySettings(const std::string &body, std::string &err) = 0;
  virtual ApiResult releaseAssets() = 0;              // before an asset pack upload
};
enum class ApiResult { Ok, Invalid, Busy };           // Busy -> 503
```

Dependency direction: `core/` declares the interface; `main/device_api.cpp` includes `app/`, `model/` and `ui/ui_cmd.h`
(the command queue API, which has no LVGL types); nothing below `main/` includes `main/`. `check_layers.py` treats
`firmware/main/` as the only place allowed to include every layer.

### 4.6 `GET /screen` semantics

Product contract today [CODE `core/net.cpp:205-221`, `Touch349Board::show/snapshot`]: on the pushed-image page it
returns the pushed image buffer as received (no overlay); otherwise it returns the last frame composed for the panel,
brightness overlay included, never a CRT transition frame; it answers `404` only before the first frame exists.
The target keeps this contract and defines the edge cases:

| Situation | `/screen` returns |
|---|---|
| Normal operation | the **last completed logical frame**: the LVGL frame buffer as it stands after the most recent finished refresh, including everything on `lv_layer_top()` (brightness overlay, banner, volume) |
| Pushed-image page | the pushed image buffer as received (unchanged contract) |
| During a CRT transition | the logical frame under the transition (transition frames are never returned, as today) |
| Display off / UI suspended | the last logical frame rendered before suspension (the UI does not render while off; today a dirty render could still update the canvas while dark — a deliberate simplification) |
| Panel transfer failed (`Failed`/`Faulted`) | still the logical frame: `/screen` reports what the device composed, not what the panel acknowledged. Transfer health is reported separately in `/diag` (flush failures, recoveries) |
| Before the first frame | `404` (unchanged) |

### 4.7 Presentation model (`model/`)

```cpp
enum class Page : uint8_t { /* = today's Mode values, same order, MODE_NAMES stays the public vocabulary */ };

struct UiModel {                    // owned by the UI task; other tasks reach it only through UiCmd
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

Global rules that are product behaviour today and move here: ring order and hiding (`PAGES[]`,
`settings::pageHidden`), auto page over ambient pages, first-visit hints (NVS `gadget/hints2`), low-battery prompt
semantics, "any touch stops a ringing alarm / a finished egg timer", vertical swipe = volume except on Settings,
horizontal swipe closes an app unless the game locks swipes.

### 4.8 UI runtime ↔ screens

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

**Failed flushes.** The flush callback always calls `lv_display_flush_ready()` (LVGL would otherwise wait forever).
On `PushResult::Failed` it counts the failure and sets a "re-push" flag; the loop then pushes the unchanged frame buffer
again on its next pass (bounded: at most one retry per loop pass, backing off after three consecutive failures), so a
frame lost on the bus is resent even if nothing is invalidated. Because the frame buffer is the complete picture
(`DIRECT` mode), no LVGL area needs re-rendering. On `Faulted` the UI stops calling `lv_timer_handler` for rendering
and the system escalates (section 4.1).

### 4.9 Theme (`ui/theme/`)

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

As built (stage 5): the per-screen parts are one `Looks` table per theme (`ThemeDef.looks`, `ui/theme/theme_def.h`:
`ClockLook`, `TimerLook`, `WeatherLook`, `MenuLook`, `SceneLook`, `RunnerLook`, `RadioLook`, `BlackjackLook` and the
bright text role), filled in `themes/<key>.cpp` next to the palette. Screens do not call `active()`: `ui::screens` is
given the theme (`screens::setTheme(const ThemeDef &)`) and passes it to every screen's create function, which keeps it
for its updates; the overlays take it per show. Where a look keeps the VFD's way behind one flag (`glass`, `segments`,
`dot_sky`), the flag names the style, not the theme. `tools/check_layers.py --strict` fails on `theme::current()`,
`theme::currentId()`, `theme::fromKey` or a theme id in `ui/screens` and `ui/components`.

## 5. Concurrency, ownership, lifecycle

### 5.1 Execution contexts

| Context | Runs | May touch LVGL | Owns |
|---|---|---|---|
| UI task (main task, core 1, prio 1, 8 KB stack, re-measured with LVGL) | `loop()`: command queue, app tick, model, input, `ui::update`, `lv_timer_handler`, flush/push | **yes, only here** | LVGL, model, alarm/timers/display policy state, frame buffer, DMA chunks (via HAL), pushed-image buffer in display |
| HTTP server task | handlers via `DeviceApi` (section 4.4) | no | its snapshot buffer, the image buffer it is filling, reply slot, OTA writer |
| radio, radio_net, motion, weather, iplookup, update_check (core 0) | services | no | their state; publish snapshots per 4.2, call `app_notify_ui()` |
| ISRs (touch IRQ, buttons, flush done) | wake the loop, clear in-flight flags, give semaphores | no | nothing |

During stages 1-3 the HTTP task still runs under `http::lock` (transitional); from stage 4 on, the lock is gone and
section 4.4 applies.

### 5.2 Loop

```
loop():
  watchdog feed
  power.sleepIfDue()                          // may light-sleep; display already suspended by then
  drain UiCmd queue (bounded per pass)        // HTTP and service commands, snapshot requests, asset release
  Net_Loop(); sensors (5 s)
  app.tick(now)                               // alarm, egg timer, study timer, display policy, auto page inputs
  model.sync()                                // read service snapshots, bump rev, hints/banners expiry
  if hal::touch::wanted(): lv_indev_read(touch_indev)      // event-mode pointer device
  buttons -> app.display_policy / model intents
  ui.update(model)                            // screen swap or update; theme switch happens here (5.5)
  wait = ui.run()                             // lv_timer_handler: animations, refresh, flush -> push_frame
  if re-push pending: push again (4.8)
  publish StatusSnapshot if changed
  wait = min(wait, hal idle hint (30 ms while a finger is down / V1 polling, else 50 ms cap or longer))
  ulTaskNotifyTake(wait)                      // woken by ISRs, app_notify_ui(), UiCmd posts
```

Idle behaviour must match today: with no animation, no finger and no request, the loop sleeps until the next timer.
LVGL's display refresh timer must not wake the loop when nothing is invalid; stage 1 verifies this on LVGL 9.6 and, if
the refresh timer stays periodic, drives refresh explicitly (`lv_display_delete_refr_timer` + `lv_refr_now` when
invalid areas exist).

### 5.3 Buffers and ownership

| Buffer | Memory | Owner | Lifetime | Notes |
|---|---|---|---|---|
| LVGL frame buffer 640x172 RGB565 (220 160 B) | PSRAM | `ui/runtime` (UI task) | boot → forever | `DIRECT` mode; read by `push_frame` and copied for `/screen` by the UI task itself |
| DMA chunks 2 x 11 008 B | internal, `MALLOC_CAP_DMA` | `hal::display`; per-chunk CPU/driver ownership (4.1) | forever | only memory handed to the SPI DMA; returned only on confirmed completion or successful recovery |
| LVGL heap (objects, styles, layer draw buffers, font and image caches) | PSRAM (custom allocator or TLSF pool allocated in PSRAM) | LVGL | forever; contents per screen | size from stage 2 measurement, start 256 KB |
| Pixel surface buffers (px 320x86 indexed, RGB565 output if cached) | PSRAM | the surface widget | widget lifetime | freed in `LV_EVENT_DELETE` |
| Decoded retro picture (220 160 B) | PSRAM | `fx/retro_picture` cache | one entry, kept across screens (today's behaviour) | released on theme change and on asset release, after its users are deleted (5.5) |
| CRT transition frame (220 160 B) | PSRAM | `fx/crt_transition` | allocated on first transition, kept | replaces `anim_` |
| Pushed image buffers 2 x 220 160 B | PSRAM | one owned by the UI (shown), one by the HTTP task (being filled); swapped by command | boot → forever | LVGL image descriptor points at the shown one (non-owning) |
| `/screen` snapshot buffer (220 160 B) | PSRAM | HTTP task | allocated on first request, kept (as today) | written by the UI task only while the HTTP task waits for it |
| Scene simulation state (today's `.bss` arrays, ~40 KB internal) | PSRAM | the scene object (`ui/scenes/`) | first visit → forever (behaviour preserved) | V-10; internal RAM returned to Wi-Fi/TLS |

Removed: `canvas_` (becomes the LVGL frame buffer), `scratch_` (overlay is an LVGL layer), U8g2 buffer.

### 5.4 Lifecycle rules

- A screen is created on entry and deleted on exit (`lv_screen_load_anim(..., auto_del=true)` or explicit delete).
  Everything it allocated is freed in its root's `LV_EVENT_DELETE`. Timers it starts are deleted in the same handler;
  animations whose `var` is one of its objects are removed by LVGL when the object is deleted, any other animation
  (custom `var`) is deleted explicitly in that handler.
- State that must outlive a screen (alarm, timers, open game's rules state, radio choice, high scores) lives in
  `app/` or `model/`, never in the screen's LVGL objects.
- Scene simulation state (fish, snow, sand, particles) keeps today's behaviour: it survives leaving and re-entering a
  page. It moves from internal `.bss` to a scene object in PSRAM, created on the page's first visit and kept; the
  scene's LVGL objects are still created and deleted with the screen. Freeing a scene's state is a later, measured
  optimisation, not part of this refactor.
- **Display off/on**: `display_policy` requests it; the UI runs the collapse transition (non-blocking, timer-driven
  frames pushed with `hal::display::push_frame`, backlight via hardware fade), then `ui::suspend()` stops screen timers
  and rendering. `resume()` invalidates the screen and plays the unfold. No LVGL work happens while the display is off.
- **Night sleep**: `app/power` asks the model whether sleep is allowed (`nightSleepBlock()` on `NightInputs`,
  `../power-management.md` 3), suspends the UI first, then Motion/Net, then enters light sleep (existing sequence,
  including its bounded handling of failed sleep entries).

### 5.5 Theme switch and shared resource lifecycle

Invariant: **no resource is freed or modified while an object still refers to it.** LVGL objects keep pointers to
styles (`lv_obj_add_style` stores the pointer), fonts (in styles), image sources and their cache entries, and
animations/timers keep pointers to their variables.

| Resource | Owner | Rule |
|---|---|---|
| `lv_style_t` sets built from a `ThemeDef` | `ui/theme` | never re-initialised in place while objects use them; rebuilt only after every user is deleted |
| Fonts (`lv_font_t` for dot matrix and 8x8 faces) | `ui/fx` | the font descriptors are static; glyph caches belong to the font and are cleared only after users are deleted |
| Image sources from the asset pack, decoded pictures | `ui/fx` | users deleted first, then `lv_image_cache_drop(src)` for each source, then the decoded buffer freed |
| Timers, animations | the screen or component that created them | deleted in the owner's `LV_EVENT_DELETE` |
| Objects on `lv_layer_top()` / `lv_layer_sys()` (banner, volume, brightness overlay) | `ui/components` | deleted and recreated with the screen on a theme switch; they reference theme styles too |

Theme switch sequence, executed only by the UI task inside `ui::update()` (never inside a refresh or a draw callback),
triggered by a `UiCmd` or by the settings screen:

1. Persist the new key (`app/settings`, NVS `theme/key`; the write is posted to the settings owner, not done inline if
   it can block).
2. Delete the active screen and every overlay object on the top and system layers (all users of the old styles,
   fonts, images, timers and animations are gone; their delete handlers free private state).
3. Drop image cache entries for the old theme's sources; release the decoded retro picture and font glyph caches.
4. Reset the old style set (`lv_style_reset`) and build the new one from the new `ThemeDef` in a second, separate set
   (two sets exist; the old one is reset only after step 2).
5. Create the screen and overlays for the current page with the new set; invalidate the display.

Model and app state are not touched, so the page, open app, game state, radio and timers continue unchanged. Asset
pack release (4.4) uses steps 2-3 without 4-5 and shows the update notice instead. A heap check after N switches
proves no leak (stage 3).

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
- LVGL partial render with small internal buffers: the current driver cannot send partial windows over QSPI (section 1); investigating the controller is out of scope.
- LVGL software rotation (`LV_DISPLAY_ROTATION_90`): the existing push already rotates while DMA runs, for free.
- Per-theme screen subclasses or a widget inheritance tree: explicitly what this refactor removes.
- Mirroring the model into `lv_subject` observers: adds a binding layer; screens pull views on `rev` change instead.
