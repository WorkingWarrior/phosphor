# 03 · Migration roadmap, acceptance criteria, validation plan

Target: `02-target-architecture.md`. Every stage ends with firmware that builds and offers every feature. Old and new
GUI coexist only through the stage-1 bridge, which is deleted in stage 5. Internal APIs are not kept for
compatibility; product behaviour, the HTTP API, NVS keys and the settings file are.

## Gates

Two kinds of gate, so that validation is proportionate and does not stall implementation.

- **Continue gate** (every pull request and every stage): the firmware builds with ESP-IDF 6.1, all host tests pass,
  the layer and i18n checks pass, and a **proportionate smoke test** on the board passes *when a board is available*
  (5-15 min, the items listed for the stage). If no board is available, the smoke test is recorded as **not executed**
  with what is to be run, and implementation continues. Missing hardware means missing validation, not a stop.
- **Closure gate** (before the refactor is declared complete, stage 6): long runs, detailed measurements against the
  baseline, complete visual review of every screen in every theme, sleep and power validation, every hardware item
  that was "not executed" earlier. All mandatory; none of them blocks earlier stages.

A hardware failure found by a smoke test is investigated before the next stage builds on the affected area; a failure in
an unrelated area does not stop other work.

Evidence labels: **[HOST]** CI or a developer machine without the board, **[HW]** on the board (state the revision:
V2 is the tested one; V1 when available), **[CLOSURE]** collected for the closure gate.

## Theme character, not pixel identity

Every theme must keep its character: palette, fonts, the machine-specific effects (VFD ghosts and glow, C64 border and
cursor, Amiga chrome and copper bands, 2600 blocks), its pictures and animations, and the information each screen
shows. Exact pixel positions are not a requirement. Layout changes are allowed where they follow from the new
architecture, readability or consistency between screens (for example a shared status component replacing three
slightly different ones), as long as touch targets stay at least 48 px and text that carries information stays at
least 14 px tall (`design/themes/PRODUCT.md`). Each deliberate visible change is listed with its reason in
`architecture/gui-lvgl/visual-changes.md` (created in stage 3a) so the owner can review them together; the owner's
review of the reference comparison is part of the closure gate.

## 0. Compatibility contract (holds for every stage)

| Item | Must stay |
|---|---|
| HTTP | `/status` fields and `MODE_NAMES` values, `/page`, `/cmd` names and arguments (radio, vol, alarm, timer, theme, app, menu, hints, touch, radiotest, snow, radioface, sky), `/text`, `/image` (RGB565 LE 640x172), `/screen` (semantics in `02` 4.6), `/brightness`, `/display`, `/beep`, `/clock`, `/name`, `/wifi-reset`, `/api/settings`, `/settings`, `/update`, `/assets`, `/power` and `/cmd battsim` with its `X-Phosphor` header (PR #1, `../power-management.md` 8). New: `/diag`; new `503` answers when a command queue is full or a hand-off times out |
| NVS namespaces | `gadget` (`al_on`, `al_h`, `al_m`, `egg`, `volume`, `st2`, `hints2`, ...), `ui` (`cycle`, `xmas`; corrected at stage 0 from the code), `theme` (`key`, `natural` + the pre-1.1 migrations), `rlcd` (`bright`, `tz`, and from PR #1 `lowcut`, `rtc_off`), `plog` (`r00`..`r39`, PR #1), `radio`, `play`, `games`, `tools`, `fsmove`; the full key list is frozen in `tools/check_nvs_keys.py` (stage 0) |
| Settings | `settings.txt` format on LittleFS `ffat` (`Settings.h`) |
| Flash layout | `partitions.csv` unchanged; asset pack format unchanged (new asset kinds only as new entries) |
| Behaviour | gestures and thresholds, ring order and hiding, hints, alarm, timers, auto page, dimming, night sleep rules, button semantics, CRT transitions, every theme's character |

## 1. Stages

### Stage 0 · Baseline and instrumentation (no visible change)

Work:
1. **Reference captures.** `tools/hil/capture_screens.py`: for each theme (`/cmd theme`), each page (`/page`), each app
   (`/cmd app`), settings items (`/cmd menu`), skies (`/cmd sky`) and system pages (`/text`, `/page info`), fetch
   `GET /screen`, write PNGs to `architecture/gui-lvgl/reference/<theme>/<page>.png` with an index (firmware version,
   board revision, date). Animated pages: three captures 1 s apart.
2. **Instrumentation** (permanent, cheap counters) under a new `GET /diag`: frame render and push time, loop wake-ups
   per second, fps per page, flush failures and recoveries, radio I2S underruns and ring-buffer minimum fill (new
   counters in `Radio.cpp`), heap free / minimum free / largest block for internal and PSRAM, stack high-water marks of
   the main, radio and radio_net tasks, FreeRTOS run-time stats per task.
3. **Gesture classifier extraction**: the pure part of `trackGesture` into a function with host tests encoding today's
   thresholds (50 px, 34 px, 6/5, 700 ms, < 20 px). Behaviour unchanged.
4. **NVS key freeze test** [HOST].
5. `tools/check_layers.py` in report-only mode.

Continue gate: build, host tests (existing + gesture + NVS freeze); [HW] boot and a quick look at `/diag` if a board is
available.
For closure: [CLOSURE] reference set for all four themes and the baseline table in `architecture/gui-lvgl/baseline.md`
(idle wake-ups/s on the clock page, frame time per page per theme, UI task CPU %, internal/PSRAM minimum free after
30 min with an HTTPS MP3 station, underruns during 30 min of page and theme cycling). These should be captured as early
as hardware allows, because later comparisons need them, but stage 1 may start without them.

### Stage 1 · LVGL runtime, HAL display/input, legacy bridge

Work:
1. Add `lvgl/lvgl ~9.6.0` to `idf_component.yml`, lock it, configure through `CONFIG_LV_*` in `sdkconfig.defaults`
   (`02` section 7). PSRAM allocator, `lv_tick_set_cb`.
2. Extract `hal/display` and `hal/touch` from `Touch349Board`. In the same step fix **F-07**: explicit per-chunk DMA
   ownership, no reuse after a timeout without confirmed completion or successful recovery, error propagation from the
   vendored `draw_bitmap` (documented local patch), `PushResult` (`02` 4.1).
3. `ui/runtime`: display in `DIRECT` mode with the 640x172 PSRAM frame buffer, flush on last area → `push_frame`,
   failed-flush handling (`02` 4.8); pointer device in event mode fed by `hal::touch`; gesture classifier in the input
   path; `ui::run()` in the loop.
4. **Legacy bridge**: one LVGL screen showing the legacy canvas (`canvas_`) as an RGB565 image, invalidated when the
   legacy code renders. Legacy gesture handlers receive classified gestures from the new input path. System pages
   still use U8g2 through the bridge. `http::lock` stays (transitional).
5. Verify on LVGL 9.6 sources and on HW: (a) the display refresh timer does not wake the loop when nothing is invalid
   (else drive refresh explicitly); (b) a recognised swipe never also produces a tap/click; (c) a game's touch-down
   action fires on press (`Apps_TouchDown` semantics); (d) `/cmd touch` injects into the same path.
6. `GET /screen` from the LVGL frame buffer with the semantics of `02` 4.6.

Continue gate: build, host tests (gesture, `push_frame` ownership logic tested on the host against a fake panel IO that
can drop or delay completions); [HW] smoke if available: boot, a few pages in two themes, swipe/tap/hold, `/screen`,
radio plays while pages change.
For closure: [CLOSURE] idle wake-ups/s on the clock page ≤ baseline + 10 %; underruns during 30 min cycling equal to the
baseline; internal RAM minimum free ≥ baseline − 4 KB; a forced flush timeout (fault injection) recovers without
reusing a busy chunk.

### Stage 2 · Foundations: theme data, shared effects, model, application core

Work:
1. `ui/theme`: `ThemeDef` for VFD, C64, Amiga, 2600 from `Theme.cpp`, `RetroArtTable.h` and the layout constants in the
   current renderers; style builder with two style sets; theme switch sequence (`02` 5.5). NVS handling moves to
   `app/settings` with the pre-1.1 migrations unchanged.
2. `ui/fx`: `dot_font`, `bitmap8_font` (generator template in `design/themes/export_fonts.py`), `dot_label`, `seg7`
   (four faces), `dot_matrix`, `pixel_surface`, `pack_image`, `retro_picture`, `visualizer` skeleton.
3. `ui/components`: banner, volume overlay, brightness overlay on `lv_layer_top()` (removes `scratch_` and
   `drawLevelOverlay`), status/battery.
4. `app/`: alarm, egg timer, study timer, display policy (levels, BOOT stepping, night dim, low-battery dim, requested vs
   applied), power (night sleep orchestration) extracted from `Gadget.cpp` and `Touch349Board.cpp`, with host tests.
   Backlight fades become non-blocking (LEDC hardware fade).
5. Cross-task fixes **F-01 to F-06** (`02` 4.2): radio command queue and analysis snapshot, motion snapshot and knock
   counter, settings snapshot, lookup and update-check results.
6. `model/`: `UiModel`, ring/visibility, hints, banners, auto page, intents, views; host tests that replay today's rules.
7. A development-only gallery screen (Kconfig switch) showing every effect and component in every theme.
8. Optional: an LVGL host build that renders screens headless to PNG for review in CI.
9. Spikes with numbers when hardware is available: pixel-surface copy cost, LVGL heap peak, UI stack high-water mark.

Continue gate: build; host tests for alarm, egg timer, display policy, ring/hints/auto page, intents, seqlock/snapshot
helpers (including a multi-threaded host test with `std::thread`), theme table sanity (every slot inside 640x172, touch
targets ≥ 48 px, every theme defines every screen's layout); [HW] smoke if available: gallery in all four themes,
brightness overlay and BOOT stepping.
For closure: [CLOSURE] spike numbers in `baseline.md`; LVGL heap and stack sizes fixed from them; loop latency during a
backlight fade < 20 ms.

### Stage 3 · Screens, in batches

Each batch is its own pull request. A batch adds the new screens, routes their pages to them, and **deletes the legacy
code that drew those pages in the same PR**.

| Batch | Screens | Legacy removed in the batch |
|---|---|---|
| 3a | clock, timer, weather, radio (+ visualizer, dot-matrix sky) | `drawClock/drawRadio/drawWeather/drawTimer`, sky code in `Gadget.cpp`; `ClockFaces.cpp` (clock/radio parts), `WeatherFaces.cpp`, `TimerFaces.cpp`, `MachineDigits.cpp`, `Rocket.cpp`, `RadioFace.cpp` drawing |
| 3b | aquarium, snow, fire, sea, wave, lava, hourglass, study | scene draw entry points; `RetroScene` split finished; `px::present/overlay` |
| 3c | tools and play menus, level, coin, breathe, score, lamp | `Apps_DrawMenu`, `ToolApps.cpp` drawing (`*Machine`) |
| 3d | Lighthouse Keeper, 21, Runner | game drawing; rules moved to `app/games/` with host tests (blackjack scoring and dealer rules, fener ship spawning) |
| 3e | settings, info, message (auto-fit), pushed image, setup with QR, notices — system pages in the theme fonts (D-1) | `SettingsUi.cpp` drawing, `Touch349Ui.cpp`; U8g2 no longer called |

Continue gate per batch: build; model/app host tests for the batch's behaviour; [HW] smoke if available: each new
screen in each theme shows the same information, works with the same gestures (touch zones checked with `/cmd touch`),
and looks recognisably like its theme; one quick theme switch on each new screen; deliberate visual changes added to
`visual-changes.md`.
For closure: [CLOSURE] full review against the references; leak check (enter/leave each screen 50 times and switch theme
20 times on it, internal and PSRAM free return to the starting level, no monotonic decrease over three cycles); frame
time per page ≤ baseline + 20 % and animation periods as before; 30 min radio during page cycling with 0 underruns;
batch 3e: Wi-Fi setup QR readable by a phone, OTA notices shown.

### Stage 4 · Board split, HTTP without the global lock, power and transitions

Work: `core/DeviceApi.h` implemented in the composition root `firmware/main/device_api.cpp` (`02` 4.5); UI command queue,
reply slot, status snapshot and buffer hand-offs (`02` 4.4); `http::lock` removed; `core/net.cpp` no longer touches
`state` or presentation members of `Board`; `Board` reduced to HAL (or removed in favour of `hal/` functions); asset
release protocol before `/assets` unmaps the pack; buttons → `app/display_policy` and model intents; CRT collapse/unfold
as `fx/crt_transition` (timer-driven, non-blocking); `ui::suspend/resume`; night sleep in `app/power`.

Continue gate: build; `check_layers.py` clean for `core/`, `app/`, `model/`, `hal/`; host tests for the command queue,
reply generation handling (late reply discarded) and image buffer ownership; [HW] smoke if available: `/page`, `/cmd`,
`/text`, `/image`, `/screen` while an animated page runs; PWR tap off/on with transitions; touch wakes a dark screen
without acting; an OTA upload of the same build while the clock page animates.
For closure: [CLOSURE] GUI frame cadence unaffected during an OTA upload and an asset upload (frame-time trace); PWR hold
3 s power-off on battery; BOOT hold 5 s Wi-Fi reset (on a board whose Wi-Fi may be reset); alarm and timer fire with the
screen off; night sleep entered and left by touch, by button and by the 30 s step, Wi-Fi back after wake; no rendering
while the display is off (frame counter).

### Stage 5 · Removal

Remove `components/u8g2`, `U8g2Canvas.*`, `Touch349Ui.cpp`, the `vfd::` drawing API (font data stays in `fx/`),
remaining `ClockFaces.cpp`, `components/ricmoo_qrcode`, the `espressif/qrcode` dependency, the legacy bridge,
`boards/touch349/` as a directory, `Mode::AquariumNight` only if the owner declares `/page aquarium-night` dead
(otherwise the name stays). `check_layers.py` becomes blocking in `build.sh` and CI. Update `README.md` (build section
no longer mentions U8g2), `build.sh` comments, `.github/workflows/build.yml` comments.

Continue gate: build; `grep -rn "u8g2\|U8g2" firmware/ build.sh` empty; no `theme::current`/theme ids/theme keys in
`ui/screens` or `ui/components`; size report vs baseline; [HW] smoke if available: every page once in one theme.

### Stage 6 · Closure

Run every [CLOSURE] item of every stage that is still open, the long runs of section 4.4 and the owner's final
acceptance criteria (section 3); tune the LVGL heap, refresh and frame periods; refresh `architecture/` and README; write
the final metrics table. The refactor is complete only when all of this is done; anything not executed is reported as
an open validation gap, and the refactor as partially validated.

## 2. Dependencies and parallelism

```
Stage 0 ──► Stage 1 ──► Stage 2 ──► 3a ─┬─► 3b ─┐
                                        ├─► 3c ─┼─► 3e ──► Stage 4 ──► Stage 5 ──► Stage 6
                                        └─► 3d ─┘
```

- 3b, 3c and 3d are independent after 3a (3a fixes the screen pattern) and can run in parallel worktrees; shared files
  are `ui/theme/themes/*.cpp` (layout structs) and `ui/fx/` — coordinate by adding, not editing, per batch.
- Stage 4's app extraction of buttons/power can start after stage 2 in parallel with stage 3; the transition work needs
  the frame buffer from stage 1 only.
- [CLOSURE] measurements and long runs (section 4.4) can start after stage 1 and repeat after each batch, in parallel
  with the next batch; they never hold it back.

## 3. Final acceptance criteria (owner's list, with the check for each)

| Criterion | Check |
|---|---|
| One GUI system on LVGL | no other rasteriser entry point than LVGL draw callbacks; bridge deleted [HOST grep + review] |
| All functionality available | functional checklist (section 4.3) passes on V2 [CLOSURE] |
| Themes keep their character | every reference capture has a counterpart reviewed by the owner: same palette, fonts, effects, pictures and information; deliberate layout changes listed with reasons in `visual-changes.md` [CLOSURE] |
| U8g2 removed | stage 5 grep [HOST] |
| No per-theme full-screen renderers | stage 5 grep + review of `ui/screens` [HOST] |
| App logic independent of presentation | `check_layers.py` blocking, app/model host tests compile without LVGL [HOST] |
| Screens independent of themes | stage 5 grep [HOST] |
| HAL independent of GUI | `check_layers.py` [HOST] |
| Shared resources and effects | no effect implemented in a screen file; review [HOST] |
| No audio or power regression | underruns 0 in 24 h soak; idle wake-ups/s ≤ baseline + 10 %; sleep cycles pass; power claims only with a meter [CLOSURE] |
| New theme without touching screens, app, HAL | proof: add a throwaway fifth theme in a branch (palette + layouts only) and show the diff touches only `ui/theme/` and assets [HOST] |
| Memory, size, CPU, smoothness, audio, sleep verified | final table in `baseline.md`: flash, DIRAM, `.bss`, internal/PSRAM minimum free, UI CPU %, frame times, wake-ups, underruns, sleep cycles — against the stage-0 baseline, no assumed gains [CLOSURE] |

## 4. Test and hardware validation plan

### 4.1 Host (every pull request, CI)

- Existing: `test_check_i18n.py`, `lang_test`, `runner_fair_test`, `weekday_host_test`, `check_layout.py`.
- New: gesture classifier, NVS key freeze, alarm, egg timer, study timer, display policy (levels, dim arbitration,
  requested vs applied), page ring/hints/auto page, intents, settings menu model, blackjack and fener rules, theme table
  sanity, `check_layers.py`, `check_i18n.py` extended to `src/ui`, `src/model`, `src/app`.
- Optional: LVGL headless host renders of each screen per theme to PNG, attached to the CI run for review.

### 4.2 Build (every pull request)

`./build.sh` (ESP-IDF 6.1 image in CI); record `idf.py size` and `size-components` and compare with
`audit/after/` and the stage-0 baseline. No new warnings in Phosphor code.

### 4.3 Functional checklist (full run for closure; each stage's smoke test picks the items it touches, 5-15 min)

Driven over HTTP where possible (`tools/hil/` scripts: `/page`, `/cmd theme`, `/cmd touch`, `/cmd app`, `/screen`,
`/diag`), manual where a finger or button is needed:
- boot, revision log line, Wi-Fi connect, `/status`;
- each page/app in each theme, capture and compare;
- gestures: tap, hold, swipe left/right/up/down, game touch-down, swipe-locked game;
- buttons: PWR tap/hold, BOOT tap (hold only on a board whose Wi-Fi may be reset);
- alarm (set one minute ahead with `/cmd alarm`), egg timer end, focus timer phase change;
- radio: HTTPS and HTTP station, MP3 and AAC, station change via presets, volume swipe, stall/reconnect by pulling the
  AP for 15 s;
- `/text` with long Polish and Turkish text, `/image`, `/screen`;
- OTA upload of the same build (`./build.sh <host>.local`) and the asset pack;
- display off/on; theme switch from Settings and from `/cmd theme` while radio plays.

### 4.4 Long runs and measurements (closure gate; run in parallel, never blocking a stage)

- 24 h soak: radio on an HTTPS station, page cycling every 20 s through all ambient pages, theme switch every 10 min;
  record `/diag` every minute (underruns, heap minima, largest internal block, stack HWM, resets).
- Sleep: 50 night-sleep cycles on battery (wake by touch, button, timer step), Wi-Fi reconnect time, alarm during sleep.
- Power: current per state (clock page idle, scene at 20 fps, display off, light sleep) with a USB power meter or a
  shunt; no power claim without these numbers.
- V1 board: one full smoke run when a V1 is available; until then V1 is reported as unvalidated.

### 4.5 Shared hardware

The repository has no hardware lock mechanism. Before any flashing or long run, ownership of the board must be
established through whatever lock the local harness provides (the board may be shared with other projects). Without
safe exclusive access the hardware step is deferred and reported; it is never run "optimistically". Diagnostic evidence
(log, `/diag`, core dump from the `coredump` partition) is saved before reflashing after an unexpected failure.

## 5. Risks

| Risk | Mitigation |
|---|---|
| PSRAM bandwidth: full-frame redraws at 20 fps plus the pixel-surface copy compete with audio buffers in PSRAM | underrun counters from stage 0; spike in stage 2; direct-to-layer surface rendering for opaque full-screen surfaces if needed |
| LVGL refresh timer or indev timers add idle wake-ups | verified in stage 1; explicit refresh fallback |
| Swipe/tap ambiguity changes how the device feels | classifier host tests with today's thresholds; HW checklist |
| Bitmap fonts rendered through LVGL lose exactness (kerning, baseline, scaling) | custom `lv_font_t` with fixed advance and no kerning; gallery comparison in stage 2 |
| UI task stack (8 KB) too small with LVGL | high-water mark in stage 2; raise `CONFIG_ESP_MAIN_TASK_STACK_SIZE` with the measurement as evidence |
| Flash growth | app slot is 4.5 MB with 39 % used [AUDIT]; tracked per PR |
| Bridge lingers | stage 5 is a hard gate; each batch deletes its legacy code |
| Removing `http::lock` exposes races it hid today (e.g. settings, F-04) | F-01 to F-06 fixed in stage 2, before the lock goes in stage 4; command queue and hand-off host tests |
| DMA recovery path untested in the field | fault injection on a fake panel IO on the host (stage 1) and a forced timeout on the board (closure) |
| Hardware validation lags behind implementation | every "not executed" item is tracked and must be closed in stage 6; a smoke failure blocks only the affected area |

## 6. Owner decisions taken during planning

- **D-1 · System pages' look. Decided 2026-12-16: option A (themed fonts).** Info, message, Wi-Fi setup, notices and the brightness overlay are drawn today with
  U8g2 Helvetica in one fixed look, outside the themes. Option A (recommended): they become ordinary themed screens with
  the theme fonts (VFD dot matrix, C64/Amiga 8x8), consistent with the rest and without new font assets; the message
  page keeps auto-fit by choosing pitch/scale. Option B: keep a neutral look with a new proportional LVGL font
  generated from an OFL font with Latin Extended-A (Turkish, Polish), 3-4 sizes; closer to today, adds an estimated
  100-150 KB of flash and a font licence to track. Stage 3e implements option A.
