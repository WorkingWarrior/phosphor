# GUI refactor · baseline and stage results

Measurements the later stages are compared against (`03-migration-roadmap.md`). Labels as in `architecture/README.md`:
[HW] measured on a board, [HOST] host test, [CODE] read from the sources. Nothing here is an estimate.

## Setup

- Board: Waveshare ESP32-S3-Touch-LCD-3.49, revision V2 (TE edges 17-18 in 150 ms), USB powered from the host, Wi-Fi
  to the home network. Theme atari, display on, brightness unchanged.
- Stage 0 firmware: `v2.0.3-63-gc7a955f` (origin/main with PR #1 + the stage 0 instrumentation, no LVGL).
- Stage 1 firmware: built from the stage 1 tree (reported as `v2.0.3-68-g95b407e`, the commit it was built on, plus the
  then uncommitted stage 1 changes that are the commits after it on the branch).
- Method: for each page, `POST /page`, wait 2 s, then one 10 s window of `GET /diag` counters. Radio run: volume 3,
  radio on (station 22, an HTTP MP3 stream), 9 page changes over about 55 s, then radio off and the volume restored.
  The script is a throwaway; the same counters are in `/diag` (README, GET /diag).

## Per page, stage 0 → stage 1 [HW] V2

| page | fps 0 → 1 | wakes/s 0 → 1 | render max ms 0 → 1 | push last ms 0 → 1 | main task CPU % 0 → 1 |
|---|---|---|---|---|---|
| clock | 2.0 → 2.0 | 20.5 → 18.0 | 35.4 → 54.0 | 14.2 → 14.2 | 3.5 → 5.3 |
| info | 0.9 → 1.0 | 19.3 → 18.8 | 40.7 → 60.3 | 13.9 → 14.0 | 1.9 → 3.0 |
| aquarium | 20.0 → 19.9 | 20.1 → 19.9 | 30.8 → 53.2 | 14.0 → 18.3 | 27.9 → 47.5 |
| fire | 19.9 → 19.9 | 20.0 → 19.9 | 33.7 → 52.8 | 13.7 → 18.6 | 29.0 → 47.5 |
| snow | 20.0 → 20.0 | 20.1 → 20.0 | 31.8 → 49.8 | 14.6 → 13.8 | 26.3 → 45.0 |
| sea | 19.9 → 19.8 | 20.0 → 19.8 | 32.8 → 52.8 | 14.7 → 13.9 | 29.7 → 47.6 |
| lava | 18.8 → 13.9 | 18.8 → 13.9 | 55.8 → 74.8 | 14.4 → 14.5 | 47.6 → 48.3 |
| wave | 20.0 → 17.0 | 20.1 → 17.0 | 40.8 → 62.7 | 15.1 → 18.8 | 37.0 → 48.2 |
| weather | 16.5 → 16.7 | 16.6 → 16.8 | 31.8 → 50.0 | 17.9 → 14.3 | 22.1 → 37.7 |
| radio | 19.9 → 20.0 | 20.0 → 20.0 | 27.8 → 46.6 | 18.2 → 14.4 | 22.4 → 40.9 |
| timer | 2.5 → 2.5 | 22.0 → 17.5 | 37.0 → 55.9 | 14.4 → 13.8 | 4.5 → 6.8 |
| hourglass | 19.7 → 20.0 | 19.8 → 20.0 | 25.9 → 46.7 | 14.4 → 14.6 | 23.0 → 42.0 |
| settings | 1.0 → 1.0 | 20.3 → 20.0 | 22.9 → 42.0 | 14.0 → 14.2 | 1.2 → 2.2 |
| tools | 0.0 → 0.0 | 20.0 → 20.0 | 0.0 → 0.0 | 14.4 → 14.2 | 0.1 → 0.2 |
| play | 0.0 → 0.0 | 20.0 → 20.0 | 0.0 → 0.0 | 14.6 → 13.7 | 0.1 → 0.2 |

`render` is the legacy page render plus, in stage 1, the LVGL refresh of the bridge screen; `push` is the panel
transfer of a whole frame. 10 s windows, so the fps of animated pages varies by about ±1 between runs.

## Memory and radio [HW] V2

| | stage 0 | stage 1 |
|---|---|---|
| internal free (clock page) | 72 644 | 71 644 |
| internal minimum free since boot (after the radio run) | 38 940 | 37 588 |
| internal largest block | 31 744 | 31 744 |
| PSRAM free (clock page) | 7 149 520 | 6 581 312 |
| stack free: main / radio / radio_net (bytes) | 5 952 / 4 600 / 3 980 | 4 240 / 4 568 / 3 964 |
| radio run: underruns / dry / ring minimum (bytes) | 3 / 0 / 12 288 | 2 / 0 / 24 527 |
| radio task CPU % during the run | 13.6 | 15.7 |

## Build size [HOST] (`idf.py size`, against `audit/after/summary.txt`, which predates PR #1)

| | audit/after | stage 1 | delta |
|---|---|---|---|
| phosphor.bin | 1 779 072 | 2 047 040 | +267 968 (45 % of the 4.5 MB app slot) |
| Flash code (.text) | 1 152 940 | 1 398 620 | +245 680 |
| Flash data (.rodata) | 500 008 | 522 076 | +22 068 |
| DIRAM used | 205 479 | 208 239 | +2 760 (.bss +2 544) |
| IRAM | 16 384 (full) | 16 384 (full) | 0 |

Build warnings: 0 (`./build.sh`).

## Stage 1 findings and open items

- **Idle wake-ups** [HW]: LVGL adds none. Pages that draw nothing (tools, play) wake 20.0/s in both stages: that is the
  existing loop cadence, not LVGL (there is no LVGL refresh or read timer; the refresh runs only from `present()`).
  The clock page went from 20.5 to 18.0/s, within the closure bound (≤ baseline + 10 %).
- **Frame cost of the bridge** [HW]: the LVGL refresh copies the whole 640x172 legacy canvas (PSRAM) into the LVGL frame
  buffer (PSRAM), about 9-10 ms of main-task time per frame (main CPU on 20 fps pages 26-30 % → 45-48 %). Pages that were
  already near their frame budget lose frames: lava 18.8 → 13.9 fps, wave 20.0 → 17.0 fps. This is inherent to the
  bridge (one more full-frame PSRAM copy) and goes away as screens move to LVGL objects (stages 2-3). Accepted by the
  owner in the PR #3 review: the bridge is transitional code to be removed and is not to be optimised.
- **PSRAM** [HW]: about 568 KB less free. 220 KB is the LVGL frame buffer; the remaining 348 048 B is **not attributed
  and not validated**: neither a leak nor its absence is established (two snapshots of one short run prove neither).
  Explicit stage 2 task, see "Stage 2 tasks carried over" below.
- **Main stack** [HW]: 1.7 KB less headroom (LVGL runs on the main task); 4.2 KB left.
- **Reference comparison** [HW]: 368 screens in 4 themes captured with `tools/hil/capture_screens.py` on stage 1; 139
  are byte-identical to `reference/`, the rest differ only in animation phase and live data (clock time, weather,
  dealt cards, stars), checked by eye on a sample. No layout or colour change.
- **Input** [HW] through `/cmd touch`, which now goes through LVGL's input like a finger: swipes left/right change
  the page by exactly one step; up/down change the volume and do not start the timer (a swipe never also makes a tap);
  tap starts and pauses the timer; hold resets it (long press); in the runner game a `press` on the upper half makes
  the runner jump while the finger is still down (touch-down action on press). A real finger was not tested.
- **Not executed** (closure gate, deferred by the owner): 30 min HTTPS MP3 run with page and theme cycling, minimum
  free after 30 min, forced flush timeout (fault injection) on the board, V1 board, real finger. After the review fixes
  also not executed: a deliberate call of a runtime operation from a foreign task (the owner assertion was not
  triggered on purpose; it is only shown not to fire on the paths below), a real OTA through `/update` with the
  notice, `/assets` upload, a panel push failure followed by display off/on (the retry policy is not host-tested).

## PR #3 review fixes (stage 1)

- **LVGL single owner (P1).** The owner is the task that calls `ui::init()` (the main loop task; `setup()` runs in it).
  `ui::present`, `ui::run`, `ui::touchSample` and `ui::touchCancel` check it and stop the board with a log line and a
  core dump (`abort()`) when called from another task. Thread-safe by contract, no check: `isOwner`, `ready`,
  `faulted`, `frame`, `setPanelActive` (now `suspend`/`resume`, 231f231), `touchInject` (queue). LVGL is called only from `ui/runtime/runtime.cpp`
  (`grep` of `lv_*` calls and `lvgl.h` includes outside `ExternLib`).
  - `/update` and `/assets` no longer draw in the HTTP task. A new optional `before` hook of `http::on` runs before the
    HTTP lock is taken: for an authorized request it asks the loop for the "Updating" notice (atomics plus
    `Board_WakeLoop`) and waits for it at most 500 ms, holding no lock, so the loop can always answer and nothing
    deadlocks; on timeout the upload goes ahead without the notice. The loop draws it (`Net_Loop`) and renders no page
    for 3 s, so the notice stays while the upload holds the lock; then the page comes back (`state.dirty`).
  - Every other HTTP path that reached `Touch349Board::show()` under the lock (`/brightness`, `/display`, `/cmd`,
    settings, time) now only marks the page dirty when not on the owner task; the loop redraws it on the pass the end
    of the request wakes. The CRT collapse/unfold of `/display` still pushes through `hal::display` from the HTTP task
    under the lock: no LVGL, serialised by the lock; transitional until stage 4.
  - [HW] V2: `/display` off/on, `/brightness`, five `/page` changes, theme change, `/cmd touch` swipes/tap/hold,
    `/update` with a wrong token (401, no notice) and with the right token and no file (notice on screen during the
    request, `400 no firmware file`, page back after the hold): no restart (uptime continuous), 0 flush timeouts.
- **Retry policy (P2).** One function (`pump`) sends every completed frame, whatever asked for it (a refresh through
  `flush`, or `run`): after a failure at most one attempt per loop pass, a 1 s back-off after three failures in a row,
  nothing while the panel is inactive (`ui::setPanelActive(false)`, since 231f231 `ui::suspend()`, at display off; no retry wake-ups
  then either); switching on clears the failure count and back-off, and an owed frame goes on the next attempt.
- **GUI init failure (P2).** `ui::init()` is all or nothing: if any step fails, everything made so far is released
  (`lv_deinit`, frame buffer freed, pointers cleared) and the runtime runs **Degraded** for good: `present()` sends the
  legacy picture straight to the panel (same retry policy), touches go to the gesture hooks without LVGL, `/screen`
  returns the picture last presented; HTTP, OTA, radio and alarms are unaffected. Logged once at boot.
  [HW] V2 with a temporary fault injected after `lv_display_create` (not committed): boot, clock page drawn, `/screen`
  200, `/cmd touch` swipe left/right changes the page, tap starts the timer.

## Stage 2 tasks carried over

- **Attribute the 348 048 B of PSRAM** — done in stage 2, see "Stage 2 results" below.
- **Measure render, composition and transfer separately** — done in stage 2, see "Stage 2 results" below.

## Deviations from the design in stages 0-1

| What | Why | Where documented |
|---|---|---|
| Stages 0 and 1 in one pull request | asked for together; commits stay per step | this file |
| `Faulted` restarts the board (`esp_restart` from the loop, after the log line) | recovery cannot be bounded on ESP-IDF 6.1: `esp_lcd` waits for stuck SPI transactions with `portMAX_DELAY`, so a hang ends in the task watchdog instead | `02` section 4.1 |
| Per-chunk ownership as transfer numbers and one atomic completion count, not per-chunk flags | the same guarantee; it also covers a completion that arrives before `draw_bitmap` returns, and needs no flag clearing in the ISR | `02` section 4.1 |
| `hal::display` has no `set_panel_on`; `hal::touch` has `active()` and `edgeFromIsr()` | the panel is never put to sleep on this module (sleep stops touch wake-up); the loop needs the idle bound and the shared expander IRQ | `02` section 4.1 |
| No LVGL refresh timer: `present()` refreshes synchronously when the legacy code has rendered | verification (a) of stage 1: a refresh timer would wake the loop with nothing invalid | `02` section 4.8, stage 1 item 5 |
| LVGL default theme off | one screen (the bridge), no styles to theme; turned on with the theme work in stage 2 | `sdkconfig.defaults` |
| `/cmd touch` goes through LVGL's input path (like a finger) instead of calling the gesture handlers directly; new kinds `press` and `release` | stage 1 item 5 (d). Visible differences: a tap can be used up by a page's touch-down handler as with a finger, and an unknown kind is still a tap | README, `/cmd` table |
| NVS: `cycle` and `xmas` are in the `ui` namespace | the roadmap's contract table was wrong; the freeze test follows the code | `03` stage 0 table |
| `menu-05` (CITY) of every theme not in `reference/` | it shows the owner's location | `reference/index.json` |
| The bridge costs ~9-10 ms per frame (lava and wave lose 3-5 fps) | full-frame PSRAM copy by LVGL; removed by the stage 2-3 screens | findings above |

## Stage 2 results

### PSRAM: the 348 048 B are not a stage 1 cost [HW] V2

The stage 1 table compared two different histories: stage 0 was read 54 s after boot, stage 1 at 615 s, after
`capture_screens.py` and the touch tests had run. Measured again, both firmwares from a fresh boot with the same steps
(`app-flash`, clock page, no radio):

| step | stage 0 (95b407e) | stage 2 branch (LVGL bridge) | difference |
|---|---|---|---|
| 40 s after boot | 7 149 520 | 6 924 656 | 224 864 |
| after the first `GET /screen` | 6 928 332 (−221 188) | 6 703 468 (−221 188) | 224 864 |
| each theme on clock, radio, weather, aquarium | 6 928 332 | 6 703 468 | 224 864 |
| after a full `capture_screens.py` run | 6 806 176 (−122 156) | **6 581 312** (−122 156) | 224 864 |

- The constant difference, 224 864 B, is the LVGL frame buffer (220 164 B with the allocator header, boot log) plus
  LVGL's own heap (4 524 B in 44 blocks, counted by the allocator; peak since boot 4 904 B) plus 176 B.
- The rest of the stage 1 figure is the same on stage 0: the `/screen` snapshot buffer, allocated on the first request
  and kept (221 188 B, the existing contract, `02` 5.3), and 122 156 B kept after the capture run's history (pages,
  apps, settings items, skies and system pages in every theme). The stage 2 branch reproduces the stage 1 reading to the
  byte (6 581 312) after the same history.
- Not a leak on this evidence: the theme loop changes nothing on either firmware, and the totals match after identical
  histories. What the 122 156 B are (scene state, decoded pictures, pushed-image buffer, ...) is the same code on both
  firmwares; it is left to the stage 3 leak check (enter/leave and theme cycles), not attributed here.
- Instrumentation kept: the boot log prints what each step of `ui::init` takes from PSRAM, and `/diag` reports LVGL's
  heap (`heap.lvgl.used/peak/blocks`).

### Frame time split [HOST]

`/diag` `frames` now reports three spans that never overlap: `render_us_*` (the legacy drawing, with the LVGL refresh
and the push that `present()` runs inside it subtracted), `compose_us_*` (an LVGL refresh, push excluded) and
`push_us_*` (transfer; a failed attempt counts too). Each has `last`, `max` and `avg` over the window. Before stage 2,
`render_us` included compose and push, and push was also reported on its own (counted twice).


### Brightness overlay native, `scratch_` removed [HW] V2

The legacy level overlay copied the whole frame into `scratch_` (220 160 B PSRAM) to draw over it. The overlay is now
`ui/components/brightness_overlay` on LVGL's top layer, styled by the theme; `scratch_` is gone. Checked in all four
themes (theme switch while the overlay is up, `POST /brightness?pct=60`: 2 of 5 segments lit, label and value in the
theme font).

### Development gallery [HW] V2

`CONFIG_PHOSPHOR_UI_GALLERY` (menu "Phosphor", default off) adds `POST /cmd name=gallery arg=on|overlays|off`: a native
screen on the clock page with the four digit faces (the theme's own face in its hot colours), the four text inks at two
pitches, and with `overlays` the volume overlay and the banner on top. Built with the option in a separate build
directory, flashed, and shot in all four themes (`gallery-all.png` in the review evidence); the release build has the
option off and compiles the gallery out. The gallery showed the volume overlay's unlit bars too close to the ink on the
C64 (filled ghost bars); unlit bars are now ghost outlines.

### Stage 2 continue gate

| Item | State |
|---|---|
| Build (ESP-IDF 6.1), no warnings | done, release config and gallery config |
| Host tests: alarm, egg timer, display policy | `app_host_test` passes |
| Host tests: ring, hints, auto page, gesture routing | `model_host_test` passes |
| Host tests: snapshot/seqlock helpers, multi-threaded | `snapshot_host_test` passes (reader threads with `std::thread`, atomic payload only) |
| Theme table sanity | `ui_fx_host_test`: keys, names, contrast, ramps, borders, digit faces inside their slots and clear of the right column |
| Slots inside 640x172 / touch targets ≥ 48 px / every theme defines every screen's layout | Deviation: layouts are per-theme branches in each screen's code, not a table (`02` 4.8 deviation, below); slots are checked on the board captures; there are no native touch targets yet (gestures go through `model/`), the 48 px check applies from batch 3c |
| [HW] gallery in four themes | done |
| [HW] brightness overlay | done, four themes |
| [HW] BOOT stepping | not run: needs the physical BOOT button; host-tested in `app_host_test` (level stepping) |

Deviation from `02` 4.8: screens and effects are plain `lv_obj`s with an `LV_EVENT_DRAW_MAIN` callback and state in
user data freed on `LV_EVENT_DELETE`, not custom `lv_obj_class_t`s: LVGL 9.6 keeps `lv_obj_class_t` and `lv_obj_t`
private to its sources.

## Stage 3 results

### 3a: clock page native [HW] V2

`ui/screens/clock_screen` builds the clock page from LVGL objects for all four themes: digits (`fx::digits`, one draw
event, merged runs), the right column or the C64 BASIC lines as `fx::dot_label`s, battery as styled objects, the VFD
perimeter marks and seconds dot, the C64 cursor. Data comes in as `model::ClockView`, filled by the board from the
alarm, clock and battery state; the screen never reads the board. The Amiga/2600 sky is still the legacy scene
(`RetroWorld_Draw`), shown as an `lv_image` under the native objects until batch 3b migrates scenes. The volume and
banner overlays are `ui/components` on native pages; legacy `drawClock`, `drawSecondDot`, `drawBatteryBadge`,
`ClockFaces_Draw`, `bigTime`, `atariTime` and the `ClockFace` struct are deleted. Deliberate picture changes:
`visual-changes.md`.

Clock page, 30 s windows after 3 s settle, display on, no radio. Stage 0 was measured in theme atari only (table above,
render then included compose and push); stage 0 → 3a for atari, and 3a for every theme:

| theme | fps (page cadence) | pushes/s | wakes/s | render avg/max ms | compose avg/max ms | push avg/max ms | main task CPU % |
|---|---|---|---|---|---|---|---|
| atari, stage 0 | 2.0 | 2.0 | 20.5 | —/35.4 (all three) | — | 14.2 (last) | 3.5 |
| atari, 3a | 2.0 | 2.0 | 18.0 | 10.9/11.7 | 17.0/35.5 | 14.3/14.6 | 6.0 |
| amiga, 3a | 2.0 | 2.0 | 18.0 | 11.1/12.2 | 23.8/49.4 | 14.3/15.4 | 7.4 |
| vfd, 3a | 2.0 | 2.0 | 20.0 | 0.9/1.4 | 7.2/22.6 | 14.3/14.6 | 2.7 |
| c64, 3a | 19.6 | 1.2 | 19.7 | 0.5/0.7 | 1.4/2.0 | 14.4/14.8 | 1.6 |

- VFD and C64 are cheaper than the stage 0 atari clock (CPU 2.7 % and 1.6 % against 3.5 %). C64 keeps the legacy 50 ms
  page cadence (it catches the RTC second for the cursor), but a pass with nothing changed composes and pushes nothing:
  1.2 pushes/s.
- Amiga and atari are dearer than stage 0 (CPU 6.0-7.4 % against 3.5 %; render + compose max about 47-62 ms against
  35.4 ms). Cause: the legacy sky is still drawn into the canvas every frame (render ~11 ms) and the full-screen
  `lv_image` holding it is invalidated every frame, so LVGL composes the whole screen with the chrome/flat digits and
  the shaded panel over it. This is the bridge cost carried into a native page until batch 3b makes the sky native; it is
  listed as a regression below, not optimised in the bridge (not optimising the legacy bridge, per the brief).
- Style setters invalidate even when the value is unchanged; the first measurement had C64 composing 20 times a second
  (compose 2.6 ms, CPU 16.6 %). The screen and `dot_label` now set only changed inks, visibility and spacing.

Memory, same firmware:

- Fresh boot on the native clock: PSRAM free 7 362 936. The first page with a scene sky (weather here) takes 217 620 B:
  RetroScene's background buffer (`RetroScene.cpp:100`, 640×172×2 = 220 160 B with its header), allocated once and
  kept. Not a stage 3 cost; it exists on stage 0 too and goes when batch 3b replaces the scene.
- Leak check: 8 cycles of (4 theme switches on the clock, then weather and back to clock): PSRAM free 7 139 180-7 139 224,
  internal free 62 100-62 240, LVGL heap 10 396-10 440 B in 231 blocks after every cycle. No growth.

Checked on the board: the four themes' clock (`s3b-*.png` in the review evidence), theme switches while the page is up,
the volume overlay in VFD and Amiga (`vol 100`), the page ring by gestures (clock → radio → weather → timer and back),
volume by swipes, the timer started and stopped by gesture.

Not checked: the alarm ringing on the native clock (it sounds and saves prefs on the owner's board; left for the closure
gate), the banner overlay on the clock (no command shows it on demand; it shows on an update notice or a page hint),
Degraded mode (no fault injected this stage; the code falls back to the U8g2 system clock page).

### 3a: timer page native [HW] V2

`ui/screens/timer_screen`: digits, title, set time and state (`fx::dot_label`, long lines scroll with LVGL's circular
long mode), progress as an `lv_bar`, five step buttons. Data as `model::TimerView`. The machine picture and the rocket
are still legacy, drawn into the canvas and shown as a picture (`screens/kit.h`, shared with the clock); unlike the
clock's sky they are redrawn and invalidated only when they can change (entering the page, a theme switch, the launch
running). Touch still goes through the legacy zones (the buttons are not LVGL click targets yet). Deleted:
`drawTimer`, `TimerFaces.cpp/.h`, `MachineShade`, `MachineReading`.

Checked on the board: the four themes (idle), a tap on "+1 MIN" (10:00 → 11:00), a 20 s run (running digits,
progress, "RUNNING" line) and the end (hot digits, rocket launch with smoke, "TIME'S UP!"), reset. The owner's 10:00
setting was restored after the test.

Running timer, VFD, 10 s window: page cadence 16.6/s (the legacy 60 ms), 16.6 pushes/s (the progress bar moves every
frame on a 20 s timer), render 0.6 ms, compose avg 3.0 / max 15.4 ms, push 14.0 ms, main task CPU 14.1 %.

Idle timer against stage 0 (the per-page table above, same 10 s window method), atari: page cadence 2.5/s (stage 0
2.5), 0 pushes/s (nothing changes), render avg/max 0.4/0.4 ms (stage 0 max 37.0), main task CPU 0.4 % (stage 0 4.5 %).
VFD the same (0.4 %). The running case has no stage 0 figure.

### 3a: weather page native [HW] V2

`ui/screens/weather_screen`: temperature digits (theme face, the C64's in the light BASIC wash as on the timer, shared
through `screens/kit.h` `readingDigits`), degree ring, condition, humidity and wind, the next three days (pictogram,
name, maximum). Data as `model::WeatherView`. The sky stays legacy: on the VFD its cells come from the legacy sky
animation and are shown by the new `ui/fx/dot_matrix` (an `lv_canvas`, 400x136 RGB565 in the LVGL heap: +108 800 B
PSRAM while the page is up; only the rectangle of changed cells is invalidated); on the machines the sky picture with
its rain, snow, fog or storm is drawn into the canvas and shown as a picture, redrawn only while it moves or when it
changes. The next-days view (a tap) is still the legacy `Forecast_Draw`; the board switches to the bridge for it and
back. Deleted: the legacy VFD weather drawing and `skyIcon`, `WeatherFaces_Draw`, `miniSky`, `MachineWashText`
(unused since the timer moved), `struct WeatherFace`.

Checked on the board: the four themes, the tap to the next days and back, rain (C64), snow (C64), storm (VFD,
split layout for a short condition). Leak check, 6 cycles of (4 themes x weather, tap, tap, clock): PSRAM free
6 917 680-6 917 688, internal 60 616-60 796, LVGL heap used 10 720-10 728 B. Stable.

Per page, 10 s windows, against stage 0 (weather 16.5 fps, render max 31.8 ms, CPU 22.1 %; stage 1 37.7 %):

| theme | sky | fps | pushes/s | render avg/max ms | compose avg/max ms | push avg/max ms | main task CPU % |
|---|---|---|---|---|---|---|---|
| vfd | cloud (moves) | 16.7 | 16.7 | 16.2/19.7 | 7.1/10.2 | 14.2/15.1 | 30.5 |
| c64 | cloud (still) | 16.6 | 0.0 | 0.6/0.8 | — | — | 1.0 |
| amiga | cloud (still) | 16.6 | 0.0 | 0.6/0.8 | — | — | 1.0 |
| atari | cloud (still) | 16.6 | 0.0 | 0.5/0.8 | — | — | 1.0 |

The VFD sky is the cost: the legacy animation recomputes all 3 400 cells every 60 ms (about 9 ms of the render time)
and the moving clouds change cells across the whole matrix, so the canvas repaint (about 6 ms) and the push cover most
of it each frame. That is 30.5 % against stage 0's 22.1 % (stage 1: 37.7 %). A first version that drew each dot with
`lv_draw_fill` composed for 54 ms a frame (48.5 % CPU) and was replaced. Making the sky's own animation cheaper (or
slower) is the next step for this page and is listed under the risks. The machine skies with moving weather (rain,
snow, fog, storm) redraw the picture every frame and were not measured here (the live sky was still).

### 3a: radio page native [HW] V2

`ui/screens/radio_screen`: header (channel, genre, STEREO, time), station name (VFD dot cells with ghosts; machines in
the theme face), scrolling title line (LVGL circular scroll), inline volume, dial with needle, seven genre presets,
the Amiga tracker rows and bevels, the C64 border pulse. Data as `model::RadioView` (`Gadget_RadioView`, which also
steps the spectrum, peaks and VU ballistics once a frame). New `ui/fx/visualizer` (198x94, five looks, invalidated
only when the drawn values change). The companion cells (dancers, cassette) still come from the legacy animation
(`RadioFace_Companion`) and are shown by `fx/dot_matrix`; the Amiga backdrop is the legacy picture or, without one
in the asset pack, the moving `RetroWorld` scene, drawn into the canvas. Both are 3b items. Degraded mode shows the
system clock on this page. Deleted: `drawRadio`, `RadioFaces_Draw`, `RadioFaces_Border`, `struct RadioFaceData`,
the legacy equalizer drawing (`RadioFace_DrawEq` and its six looks) and `RadioFace_DrawSlot`.

Runtime change found here: a scrolling label (an LVGL animation, 33 ms timer) refreshed and pushed the screen on its
own between page frames, so a playing radio made two full transfers per frame (28.5 pushes/s at 14.3 fps). `ui::run`
now takes the page's frame period; on pages that redraw on a period, what LVGL's timers change waits for the next
frame's `commit()`, and the loop no longer wakes for those timers. Result: one transfer per frame, 20 fps.

Checked on the board: four themes stopped and playing, the five equalizer looks and three companion states
(`/cmd radioface eq<n>`, `comp`), play and stop by tap, a preset tap (station change), the inline volume (VFD,
Amiga), the Amiga chosen preset. Leak check, 15 cycles of (4 themes, clock, radio, companion, look): LVGL heap used
38 800 → 38 740 B (585 blocks both), PSRAM free 7 086 600 → 7 086 660, internal free 31 848 → 31 852. Stable.

Playing, under the stage 0 conditions (volume 3, station 22, HTTP MP3), equalizer bars, 10 s windows, against stage 0
(radio 19.9 fps, render max 27.8 ms, push 18.2 ms, main task CPU 22.4 % in atari; stage 1 40.9 %):

| theme | fps | pushes/s | render avg/max ms | compose avg/max ms | push avg/max ms | main task CPU % | radio task CPU % | underruns |
|---|---|---|---|---|---|---|---|---|
| atari | 20.0 | 20.0 | 1.0/2.0 | 12.4/17.1 | 15.2/17.4 | 27.8-28.0 (3 runs) | 13.7-13.9 | 0 |
| vfd | 20.0 | 20.0 | 1.0/1.9 | 12.6/17.1 | 15.2/18.2 | 27.9-28.1 (2 runs) | 13.9 | 0 |
| c64 | 20.0 | 20.0 | 1.1/2.1 | 18.6/28.6 | 15.1/17.7 | 33.7-34.0 (2 runs) | 14.5-14.6 | 0 |
| amiga | 18.6 | 18.6 | 1.2/2.4 | 33.1/46.5 | 15.2/17.7 | 44.8-45.1 (2 runs) | 15.7-15.8 | 0 |

By look (atari, one run each): peaks 24.8 %, mirror 25.7 %, bars 28.0 %, scope 28.6 %, VU 29.3 %. Stopped: atari
pushes nothing (1.2 % CPU); Amiga 23.6 % (the moving backdrop). The C64 pulse first made a draw task of every stripe
in every redrawn strip (38.6 %); its fills are now culled to the area being redrawn (34 %). The Amiga figure is the
legacy `RetroWorld` backdrop changing every frame, so the whole screen is composed every frame; it goes with the
scenes in 3b and was not optimized (per the brief). Station 5 (SomaFM) gave the same atari figures within 0.5 %. One earlier atari run on station 22 gave 23.2 % (compose
8.0 ms); unexplained, possibly a title short enough not to scroll then (hypothesis, not checked). The radio task took
13.6 % at stage 0 and 13.7-15.8 % here; no underruns or dry reads in any window.

### Regressions and risks after 3a

- VFD weather: main task CPU 30.5 % against stage 0's 22.1 % (the legacy sky animation and a full-matrix repaint
  every 60 ms). Not yet fixed.
- Machine weather with moving rain, snow, fog or storm: the legacy picture redrawn every frame, not measured.
- Radio, atari and VFD: main task CPU about 28 % against stage 0's 22.4 % at the same 20 fps (scrolling title, companion
  and equalizer composed by LVGL each frame). C64 34 %. Not yet reduced; candidates are the visualizer's per-cell draw
  tasks and the companion's per-frame repaint.
- Radio, Amiga: 18.6 fps against 19.9 at stage 0 and 45 % CPU: the legacy moving backdrop forces a full-screen compose
  every frame. Transitional until the scenes are native (3b).
- `ui::run` frame coalescing: on a page with a frame period, an LVGL animation is drawn at the page's rate, not at
  LVGL's 33 ms. Pages without a period are unchanged.

| Item | State |
|---|---|
| Amiga/2600 clock CPU 6.0-7.4 % vs 3.5 % at stage 0 | Regression, bounded: comes from the legacy sky under a native page; batch 3b (native skies) removes it |
| Unfold transition not played when the screen wakes on the native clock | Deliberate (`visual-changes.md`); native transition is a later batch |
| Degraded mode shows the U8g2 system clock instead of the themed clock | Transitional, per brief; goes with the legacy renderer |

### 3b: ambient scenes native [HW] V2

Aquarium, snow globe, fire, sea, wave, lava lamp, hourglass and study run on one native screen
(`ui/screens/scene_screen`): an `fx/pixel_surface` the board rasterises, the corner text as a dot label, the theme's
frame as `styles().frame`. The volume and banner overlays are the native ones. The scenes' simulations and drawing are
unchanged; the surface's draw callback runs the scene's frame with the vfd canvas pointed at LVGL's frame buffer when
the area is the whole screen (every frame: the page invalidates the surface), so the picture is written once, where it
is shown (02 6.2). Any other area draws into the canvas and copies; `pixel_surface` falls back to an image of its own
buffer when the layer is not the RGB565 frame buffer.

`render` includes the scene's drawing inside the refresh (`Gadget_TakeSceneUs`, subtracted from `compose` by the board's
hook), so the three spans keep their stage 2 meaning.

Per scene, main task CPU %, fps, render/compose/push average ms; 10 s windows, display on. Stage 0 was measured in the
atari theme only.

| scene | stage 0 atari | atari | vfd | c64 | amiga |
|---|---|---|---|---|---|
| aquarium | 27.9 · 20.0 | 32.1 · 20 · 14.6/3.8/14.5 | 41.2 · 20 · 25.1/2.4/14.5 | 34.7 · 20 | 38.1 · 20 |
| fire | 29.0 · 19.9 | 32.2 · 20 · 16.3/2.7/14.1 | 31.8 · 20 · 16.8/1.9/14.2 | 33.3 · 20 | 45.9 · 20 |
| snow | 26.3 · 20.0 | 29.6 · 20 · 13.6/2.8/14.1 | 29.4 · 20 | 31.6 · 20 | 32.4 · 20 |
| sea | 29.7 · 19.9 | 32.9 · 20 · 17.0/2.7/14.2 | 45.7 · 20 · 30.6/1.9/14.3 | 34.9 · 20 | 35.6 · 20 |
| lava | 47.6 · 18.8 | 46.6 · 20 · 32.7/0.8/14.3 | 46.0 · 20 | 48.4 · 14.4 | 48.8 · 10.0 |
| wave | 37.0 · 20.0 | 40.2 · 20 · 23.1/3.4/14.5 | 45.0 · 20 | 47.7 · 19.9 | 48.1 · 17.8 |
| hourglass | 23.0 · 19.7 | 24.1 · 19.9 · 10.1/0.8/14.0 | 24.0 · 20 | 24.0 · 19.9 | 29.2 · 20 |
| study | not measured | 28.6 · 20 · 14.6/0.8/14.4 | 25.4 · 20 | 30.0 · 20 | 29.9 · 20 |

- Against the stage 1 bridge (fire 47.5 %, aquarium 47.5 %, hourglass 42.0 %) the bridge's full-screen copy is gone:
  compose is 0.8-5.4 ms (the frame, the corner label and, on the C64/Amiga frame styles, their border) instead of about
  18 ms. Against stage 0, atari, the scenes cost 1-4 points more CPU at the same fps; lava is 1 point less and now holds
  20 fps (18.8 at stage 0).
- An intermediate version kept the drawing in the board's render pass and copied the canvas into the frame buffer in the
  draw callback: atari fire 42.2 %, aquarium 42.7 %. Drawing in the callback took that to 32.2 % and 32.1 %.
- Sea, VFD, was at 8.8 fps (render 87 ms) on the first native build. Root cause in the scene, not the page: `sea()`
  called `sinf` with arguments up to about 1000 rad (`x * freq` on the far rows plus a drift that grows with the frame
  count), which takes newlib's slow range reduction. The phases now advance per pixel within one turn: 20 fps, render
  23-31 ms. The same pattern is likely in other legacy scenes (lava on C64/Amiga at 14.4 and 10 fps, wave Amiga 17.8);
  not investigated in this batch.
- PSRAM: the first visit of each scene in each theme allocates its lazily created buffers (about 93 KB over the first
  pass of all scenes and themes); a second pass of the same pages leaves PSRAM free unchanged (7 051 172 → 7 051 172 B on
  snow/wave VFD), so it is a bounded first-use cost, not growth.
- Leak check, 2 × 15 cycles of fire → aquarium → study → wave → theme switch on the scene page → clock: LVGL used
  10 448 → 10 572 → 10 560 B (231 → 234 → 234 blocks), PSRAM free 6 824 968 → 6 824 832 → 6 824 844 B, internal free
  59 144 → 59 016 → 59 136 B. No growth on the second run.
- Screens: all eight scenes in all four themes captured after the change; the pictures match the legacy references
  (`reference/*/study-1.png` and the 3a captures) apart from the corner text (`visual-changes.md`).
- Not measured: radio playing over a scene page (underruns), scene pages with the volume or banner overlay up,
  Degraded fallback of the scene pages on hardware.

### Regressions and risks after 3b

| Item | State |
|---|---|
| Scenes 1-4 points of CPU over stage 0 (atari) at the same fps | Regression, bounded: the LVGL refresh of the frame and the corner label (0.8-5.4 ms compose) |
| Lava C64 14.4 fps and Amiga 10 fps, wave Amiga 17.8 fps | Pre-existing in the scene code (render 52-84 ms); not compared with stage 0, which measured atari only |
| VFD aquarium 41 % and sea 46 % CPU | Scene render cost (25-31 ms), no stage 0 reference in VFD |
| Corner text one frame behind the scene | Deliberate: the scene sets it while it draws inside the refresh; the label shows it the next frame (50 ms) |
| `px::present`/`px::overlay` kept | Deviation from the 3b table: they are the scenes' pixel writers and now write the frame buffer from the surface's draw; the canvas detour and the bridge path for scenes are gone. Removing them means rewriting each scene's drawing |
| `RetroScene` split not finished; Amiga radio backdrop and Amiga/2600 clock sky still legacy `RetroWorld` pictures in the canvas | Open; next part of 3b |
| `pixel_surface` image fallback allocates a full-size buffer from the LVGL heap | Not hit on the scene pages (compose stays under 6 ms); if hit and the allocation fails, the surface is not drawn |

### 3c: tools and play menus, the five tools native [HW] V2

The tools and play menus are one native screen (`ui/screens/menu_screen`, a `model::MenuView` of tiles); the level,
coin, breathe, score and lamp are one native screen (`ui/screens/tool_screen`, a `model::ToolView`). Their rules
(level angles and zero, coin flip and landing, box-breathing phases, score arming, lamp colors and brightness steps)
moved to `app/tools.{h,cpp}` with no clock, NVS, sound or sensor access; `test/tools_host_test.cpp` covers them [HOST]
(ASan/UBSan, in CI). `gadget/ToolApps.cpp` is now glue: it feeds time, motion, NVS and touch to `app/tools` and fills the
view. `Apps_DrawMenu` and every drawing function of the five tools are gone. The lamp's presentation no longer calls the
backlight: the glue sets brightness through the core `Board` contract and restores it on exit (V-05). The suggested
`app/tools/` directory became the two files `app/tools.{h,cpp}`.

Main task CPU %, fps, pushes/s, wake-ups/s, render/compose/push average/max ms; 10 s windows after 2 s settle,
display on, no radio.

| state | main CPU % | fps | pushes/s | wakes/s | render | compose | push |
|---|---|---|---|---|---|---|---|
| stage 0, tools menu, atari | 0.1 | 0.0 | — | 20.0 | — | — | — |
| stage 0, play menu, atari | 0.1 | 0.0 | — | 20.0 | — | — | — |
| tools menu, all four themes | 0.3 | 0.0 | 0.0 | 20.0 | — | — | — |
| play menu, all four themes | 0.3 | 0.0 | 0.0 | 20.0 | — | — | — |
| coin, score, breathe, lamp at rest, all themes | 0.3 | 0.0 | 0.0 | 20.0 | — | — | — |
| breathe running, atari / vfd / c64 / amiga | 11.3 / 11.8 / 11.4 / 11.5 | 24.8 | 13.4 | 24.9 | 0.6/1.3 | 1.9-2.5/10-16 | 14.2/14.9 |
| lamp rainbow, atari | 20.8 | 20.0 | 20.0 | 20.1 | 0.5/0.8 | 6.9/9.4 | 14.6/17.2 |
| level (board at rest), atari / vfd / c64 / amiga | 1.5 / 1.4 / 1.5 / 1.1 | 16.6 | 0.1-0.6 | 33 | 0.6/1.0 | 1.0-3.0 | 14.0 |

- Menus and resting tools draw nothing, as at stage 0 (the 0.2 points of CPU are within the 0.1-0.2 % spread of the
  stage 0/1 idle pages). Stage 0 did not measure the tools themselves; their animated states have no stage 0 number.
- The level renders at its 60 ms frame period but pushes only when the bubble moves (0.1-0.6 pushes/s on a still board):
  LVGL invalidates nothing when the change-only setters see the same values.
- The rainbow lamp changes every pixel every frame, so it is one full panel transfer per frame (compose 6.9 ms fill).
- Leak check, 2 x 15 cycles of tools menu -> level -> coin -> breathe -> score -> lamp -> theme switch with the lamp open
  -> play menu -> clock: LVGL used 11 104 -> 11 180 -> 11 148 B (244 -> 246 -> 246 blocks), PSRAM free
  6 917 276 -> 6 917 192 -> 6 917 224 B, internal free 58 964 -> 58 964 -> 58 820 B. No growth on the second run.
- Gestures [HW] via `/cmd touch`: score taps both sides, reset arming (`ZNOWU?`) and reset; level hold (zero cleared);
  coin tap (flip lands, counts); breathe tap (runs); lamp taps (colors, rainbow) and up/down swipes (80 -> 70 -> 60 -> 70 %),
  brightness back at 80 % after leaving. Theme switch with each tool open: screens rebuilt in the new theme.
- Screens: menus and all five tools captured in four themes and compared with `reference/*/tools.png`, `play.png`,
  `app-*.png`; differences are listed in `visual-changes.md`.
- Shared kit: the change-only `setPos`/`setSize` moved to `kit.h` and compare style values, not coordinates (the
  coordinates lag until the next layout pass; the coin letter was placed at x 0 because of it). Radio and weather use
  the shared ones.
- Not measured: coin flip and score arming CPU (sub-second states), the lamp rainbow in the other themes, the BOOT
  button in the tools, the Degraded fallback of these pages on hardware.

### Regressions and risks after 3c

| Item | State |
|---|---|
| Machine themes' tool pictures (coin bands, star skies, court bands, wood beam) replaced by palette roles | Deliberate (`visual-changes.md`) |
| C64 texts in the light purple ink on the dark purple surface | Lower contrast than the legacy white; the stage 2 C64 roles. Open for the closure gate's visual review |
| Lamp rainbow 20.8 % CPU, one full transfer per frame | Inherent: every pixel changes; no stage 0 number |
| Tools' animated states not compared with stage 0 | Open validation item (stage 0 measured the menus only) |
| Games still draw through the legacy renderer (Apps_Draw, `App::draw`) | Done in 3d |

### 3d: the three games native [HW] V2

The 21 table, the Lighthouse Keeper and the Runner are native screens (`ui/screens/blackjack_screen`,
`fener_screen`, `runner_screen`, from `model::BlackjackView`, `FenerView`, `RunnerView`). Their rules moved to
`app/games/` with no clock, NVS, sound or sensor access and an injected random source: `blackjack` (deal, dealer on
soft 17, settling, the 10-hand match, knock input), `fener` (ship spawning by score, lanes and the gap rule, saves,
wrecks, misses and the bonus, pace, pause, tunes), `runner` (title, run, game over, best score, retry delay, zone
banner, sounds; the world's physics stay in `runner_sim.h`, moved there with `git mv` from `gadget/RunnerSim.h`, which
`runner_fair_test` still runs). Each has a host test in CI (ASan/UBSan); the fener and runner tests were checked by
mutation (fener 6/6, runner 6/6 mutants killed) [HOST]. The `gadget/Game*.cpp` files are glue: clock, `esp_random`,
NVS (same keys: `play/fener_hiA`, `fener_hiB`, `fener_tick`, `games/run_hi2`; written only on change), speaker, the
knock sensor, translated texts. `App::show` (added with 21) is the screens' hook; no game uses `App::draw` any more.

- Keeper: the LCD backdrop with the unlit segments baked in is one RGB565 image; each of the 85 segments is an A8
  image in ink plus an A8 shadow, shown or hidden on change only.
- Runner: the scrolling world (scenery, obstacles, runner) is a pixel surface (02 6.2) the glue rasterises straight
  into the frame buffer when LVGL redraws the whole strip; score, panels and the theme frame are LVGL objects over it.
  The world is redrawn only while it moves: in a run, and on the game-over screen while snow falls or a flyer is in
  sight. The legacy page redrew everything at 80 ms on the title and game-over screens.

Game states from a fresh boot, theme atari, display on, no radio; 10 s `/diag` windows after 2 s settle
(`gamebench.py`: 21 start, 21 player turn after a tap at 573,142, keeper title, keeper game A after a tap at 200,100,
runner title, runner after a tap at 300,60, which runs into the first crate within a second, so the window is the
game-over screen). Stage 0 is c7a955f with the stage 1 `core/Diag` grafted (its render time includes the push; it has
no averages).

| state | stage 0 CPU % / fps / pushes/s / wakes/s | 3d CPU % / fps / pushes/s / wakes/s | 3d render | 3d compose | 3d push |
|---|---|---|---|---|---|
| 21 start | 22.3 / 15.2 / 15.2 / 15.3 | 2.3 / 14.9 / 1.0 / 27.8 | 0.8/6.0 | 8.6/9.4 | 14.5/15.1 |
| 21 player turn | 21.8 / 14.3 / 14.3 / 14.4 | 1.9 / 14.4 / 0.6 / 28.0 | 0.8/5.8 | 8.7/9.5 | 14.4/14.7 |
| keeper title | 39.7 / 24.4 / 24.4 / 24.6 | 4.2 / 24.4 / 2.0 / 24.5 | 0.2/0.9 | 21.2/40.6 | 14.2/14.9 |
| keeper game A | 37.8 / 24.4 / 24.4 / 29.1 | 4.1 / 24.5 / 2.6 / 52.4 | 0.2/1.0 | 10.9/46.2 | 14.3/15.3 |
| runner title | 16.6 / 12.5 / 12.5 / 35.3 | 0.6 / 12.5 / 0.0 / 25.0 | 0.3/0.3 | — | — |
| runner game over (crate) | 16.4 / 12.5 / 12.5 / 35.8 | 0.6 / 12.5 / 0.0 / 25.0 | 0.3/0.3 | — | — |

The run itself (`runwin.py`: 6 runs, the window is the first 0.8 s before the first crate, atari), native against
the legacy runner of e6a47cd (the commit before the migration; stage 0 has no number for this window):

| runner, running | CPU % | fps = pushes/s | render | compose | push |
|---|---|---|---|---|---|
| legacy (e6a47cd) | 46.8-47.0 | 22.7 | 9.8-10.0/13-14 | 18.2-18.4/19-23 | 14.1-14.3/15-18 |
| native (8dfc4db) | 45.3-45.4 | 34.6 | 0.5-0.6/0.8-1.7 | 12.5-12.7/15-18 | 14.2-14.3/15-18 |

- In a run the frame period is 1 ms (as before): the loop renders as fast as compose plus push allow, so the native
  page draws 52 % more frames at the same CPU. The game's physics steps by 8 ms whatever the frame rate.
- Keeper compose: of the title's ~20 ms, the fixed refresh cost is ~9 ms (also seen on 21), the shadow images ~6 ms,
  the backdrop ~3 ms (measured by removing each). Spikes of up to 46-116 ms appear in game A windows at game over,
  when all segments blink lit at once, and at the return to the title; input is ignored then.
- Fener screen: LVGL peak ~321 KB while it is open (220 KB backdrop plus the masks), freed on leave.
- Leak checks, 2 x 12 cycles each with a theme switch per cycle:
  21 (play -> 21 -> 3 taps -> poke -> theme -> clock): LVGL used 13 568 (after boot history) -> 11 336 -> 11 336 B
  (308 -> 250 -> 250 blocks), PSRAM free 6 863 324 -> 6 865 788 -> 6 865 788, internal 58 364 -> 58 232 -> 58 236.
  Keeper (play -> keeper -> game A -> pause hold -> theme -> clock): LVGL used 10 996 -> 10 508 -> 10 528 B
  (256 -> 233 -> 233), PSRAM free 6 917 336 -> 6 917 916 -> 6 917 896, internal 58 124 -> 58 236 -> 58 360.
  Runner (play -> runner -> run -> jump -> theme -> retry -> clock): LVGL used 10 140 -> 13 200 -> 13 212 B
  (226 -> 300 -> 300; the first run fills the font and image caches of the four themes), PSRAM free
  7 139 500 -> 7 136 144 -> 7 136 132, internal 58 012 -> 57 884 -> 58 244. No growth on the second run in any game.
- Gestures [HW] via `/cmd touch`: 21 full match by taps to the end (`ZNOWU`), poke bubble, hit and stand, dealer bust;
  keeper start, keeper moves, ships move, a miss lights, hold pauses, tap resumes, swipe left leaves; runner tap starts,
  upper half jumps, crash, retry after the delay. A theme switch mid-game keeps the game's state and rebuilds the
  screen in the new theme (21 mid-hand, keeper paused, runner on the game-over screen).
- Screens: all three games captured in four themes (title, play, game over); differences in `visual-changes.md`.
- Not measured: the runner's later zones (desert, city, snow) and their banner on hardware (the host test covers the
  banner timer); a full keeper game to its natural end at high pace; the Degraded fallback of the game pages.

### Regressions and risks after 3d

| Item | State |
|---|---|
| 21 wake-ups 28/s vs 15/s at stage 0 | Open observation: CPU is 10x lower, so the wakes are cheap; not yet explained |
| Keeper game over: compose frames up to ~100 ms while all segments blink | Accepted risk: input is ignored on that screen; the keeper's CPU fell from ~38-40 % to ~4 % |
| Keeper game A wake-ups 52/s vs 29/s at stage 0 | Open observation, as for 21 |
| Runner in a run: 45 % CPU | Inherent to the 1 ms frame period (as the legacy page); a frame cap is a product decision, not taken here |
| Games' Degraded fallback not checked on hardware | Open validation item |

### 3e: system pages and settings native [HW] V2

Information, message, pushed image, Wi-Fi setup and the notices are native screens (`ui/screens/system_screen`, from
`model::InfoView`, `MessageView`, `NoticeView`, `SetupView`); the settings page is `ui/screens/settings_screen` from
`model::SettingsView`, filled by `gadget/SettingsUi` (which no longer draws; since 1079280 `model/settings_menu`). Its tap
zones, list window and stepped values moved to `app/settings_menu` (now `model/settings_menu`) (`test/settings_menu_host_test.cpp`, in CI) [HOST]. Word wrap and auto-fit for the
dot faces are `ui/fx/text_fit` (tested in `ui_fx_host_test`) [HOST]. Both QR codes are `lv_qrcode`
(`CONFIG_LV_USE_QRCODE`); U8g2, `espressif/qrcode` and ricmoo QRCode are no longer called (the components are removed in
stage 5). Setup and notices are committed at once (`presentNative`), since the code that shows them then blocks the
loop. Degraded draws plain text pages with the legacy kit (transitional). App image 0x1fcb80 -> 0x1ea200 B (-75 KB, the
U8g2 fonts no longer linked); 57 % of the app partition free.

Theme atari, display on, no radio; 2 s settle, 10 s `/diag` window (`sysbench.py`, the stage 0 method):

| page | stage 0 CPU % / fps / wakes/s / render max | 3e CPU % / fps / pushes/s / wakes/s | 3e render avg/max | 3e compose avg/max | 3e push |
|---|---|---|---|---|---|
| info | 1.9 / 0.9 / 19.3 / 40.7 | 1.2 / 1.0 / 1.0 / 19.6 | 2.2/2.5 | 1.7/4.7 | 14.1 |
| message | not measured | 0.3 / 0 / 0 / 20.0 | — | — | — |
| settings, value item | 1.2 / 1.0 / 20.3 / 22.9 | 0.3 / 1.0 / 0 / 20.1 | 0.4/0.4 | — | — |
| settings, help page | — | 0.3 / 1.0 / 0 / 20.1 | 0.5/0.5 | — | — |
| settings, Wi-Fi with QR | — | 0.8 / 1.0 / 0.2 / 19.9 | 2.8/8.2 | 30.3/30.7 | 14.0 |

- Settings renders once a second (its frame period) but pushes nothing while nothing changes: the list's setters are
  change-only and the right panel is rebuilt only when its content differs. On the Wi-Fi item the signal line changes
  every few seconds; the panel's lines are rebuilt then (compose ~30 ms, 0.2 pushes/s). The QR code is a separate
  object, regenerated only when its URL changes (it was regenerated with the panel in a first version: 1.4 % CPU).
- The information page pushes once a second (its clock and uptime); render 2.2 ms against the legacy 40.7 ms max.
- Leak checks:
  System pages, 2 x 40 cycles (info -> message -> notice -> setup -> /image, in each of the four themes): LVGL used
  11 272 -> 10 988 -> 11 024 B (261 -> 243 -> 243 blocks), PSRAM free 6 931 120 -> 6 710 288 -> 6 710 252, internal
  58 228 -> 58 260 -> 58 392. The one-time 220 832 B PSRAM step is the `/image` upload buffer (`core/net.cpp`,
  frame + 512 B, allocated on the first upload and kept); no growth on the second run.
  Settings, 2 x 20 cycles (seven items, a tap, in each of the four themes): LVGL used 11 044 -> 10 756 -> 10 760 B
  (236 -> 237 -> 237), PSRAM free 6 931 448 -> 6 931 732 -> 6 931 728, internal 58 428 -> 58 760 -> 58 632.
- Gestures [HW] via `/cmd touch`: a tap on info and on a message goes back to the clock; settings help page next and
  back (wraps 1/11 -> 11/11), a list row tap selects it, a swipe steps the list.
- Screens: every system page and seven settings items captured in four themes; the setup and settings QR codes decode
  from the captures (zbar) in all four themes.
- Not tested: the setup portal and its QR read by a phone (closure gate), the OTA and Wi-Fi reset notices on the
  owner's board (not triggered on purpose), the settings Wi-Fi hold and its banner (a second hold resets Wi-Fi; not
  done on the owner's board), the Degraded fallbacks on hardware.

### Regressions and risks after 3e

| Item | State |
|---|---|
| Weather forecast view | Done after the first 3e commit: native `ForecastScreen` (`ui/screens/weather_screen`), `Forecast.cpp` deleted. [HW] four themes, the tap toggles both ways, 2 x 40 forecast/weather toggles with theme switches: LVGL used 11 992 -> 11 988 -> 11 996 B (269 blocks), PSRAM and internal flat. In the forecast (atari) main CPU 1.3 %, 0.1 pushes/s, render 0.6 ms avg; it renders at the weather page's 16.7 Hz frame period and pushes only on change, 33 wakes/s (the weather page's period). Stage 0 had no separate forecast figure. No page draws through `Gadget_Render` now; the path stays for an app with a legacy `draw` (none left) until stage 5 removes the bridge |
| Settings Wi-Fi item: compose ~30 ms on each signal change | Accepted: 0.8 % CPU, below the stage 0 settings page (1.2 %) |
| Settings on the 8 px faces: long lines close their letters by up to two pitches | Deliberate (`visual-changes.md`); open for the closure gate's visual review |
| Setup QR and OTA/Wi-Fi notices not checked on a real portal or update | Open closure items |
| Degraded fallbacks of the system and settings pages not checked on hardware | Open validation item |
| U8g2, espressif/qrcode, ricmoo QRCode still in the build files | Removed in stage 5 (nothing calls them) |

## Stage 4 results

All [HOST] unless marked. The Phosphor board was not connected while this was done (no USB device, no answer at its
address), so **no [HW] evidence exists for stage 4**; every [HW] item below is an open validation item.

| Item | State |
|---|---|
| `core/DeviceApi.h`, composition root `main/device_api.cpp` | Done (da9dd9d). Every HTTP route that touched `state` or the board's presentation goes through it: `/status` reads a published `DeviceStatus` snapshot; `/screen`, `/text`, `/image`, `/brightness`, `/display`, `/beep`, `/page`, `/clock`, `/cmd`, `/api/settings` GET/POST and the `/update` error redraw run in the UI task |
| UI command queue and reply slot | Done. `ui/ui_cmd.*`: bounded queue (16), non-blocking post/take; one reply slot guarded by `ui::cmd::Handoff` (state + 24-bit generation in one atomic word): a reply that comes after its requester gave up is discarded. Waits are bounded (250 ms commands, 500 ms screen copy, 1 s asset release, 2 s settings apply); a full queue or an expired wait answers 503 |
| Image buffer ownership | Done. Two frame buffers swapped by ownership: the HTTP task fills the spare one, the UI task takes it and hands its old one back |
| `http::lock` removed | Done. `HttpServer` has no mutex; `PowerLog`'s ring got its own lock because `GET /power` now runs beside the loop |
| Asset release before `/assets` unmaps the pack | Done. `assets::release()` (atomic `readable` flag read by `ok()`, `find()`, `version()`) and `RetroScene_ReleaseAssets()` run in the UI task before `writeBegin` unmaps; `assets::begin()` restores after the upload |
| `core/net.cpp` free of `state` and board presentation | Done (a74afc8). `Net_Begin` takes `NetUi` hooks from `main.cpp` (name, setup page, notice, redraw); the device name is net.cpp's own copy. Since 521ddef net.cpp has no board object: `hal/board` constants (model, size, format, revision), `hal/rtc`, and `DeviceApi::statusExtra`/`settingsPage` |
| CRT collapse/unfold as `fx/crt_transition` | Done (4b40417). The collapse is stepped from the loop (`pumpTransition`, 10 frames at 21 ms), no longer blocking `setDisplayOn(false)`; `idleMs()` wakes the loop for the next step. Pixel identity with the old drawing checked by `crt_transition_host_test`. The unfold is still the blocking one, used only by the bridge and Degraded |
| Host tests | `ui_cmd_host_test` (sequential, plus a 20 000-iteration two-thread race of claim/cancel/finish) under ASan+UBSan and TSan; `crt_transition_host_test` under ASan+UBSan. All CI host steps pass locally |
| `Board` reduced to HAL | **Done: removed** (521ddef). See "Stages 4 and 5: the board code dissolved" below |
| Buttons -> `app/`, night sleep -> `app/power`, `ui::suspend/resume` | **Done.** `app::Buttons`/`app::buttonResponse` (e4a1d9c, host-tested) and `app::keys` (sampling and acting, 521ddef); `app::Power` over `hal/sleep` and `hal/usb` with `main/device_host.cpp` as its `PowerHost`; `ui::suspend/resume` (231f231) at display off/on, now called by `app::display` |
| [HW] smoke (`/page`, `/cmd`, `/text`, `/image`, `/screen` during an animated page; PWR tap off/on with the transition; touch wakes a dark screen without acting) | **Done** at 521ddef, 2026-12-30 (see "[HW] smoke at 521ddef" below): HTTP by script, PWR tap and touch wake by the owner at the board. The OTA upload of the same build is not run on the owner's board |
| [HW] OTA of the same build while the clock animates | **Open**, and not to be run on the owner's board without their go-ahead |
| [CLOSURE] items of stage 4 | Open (stage 6) |

App image 0x1ea200 (end of 3e) -> 0x1eb1f0 after DeviceApi (+4 KB: queue, reply slot, the API) -> 0x1eb530 now. Build
0 warnings, `check_layers.py` 0 violations at each commit.

### Regressions and risks after stage 4 (so far)

| Item | State |
|---|---|
| HTTP requests now wait for the loop (bounded) instead of taking the global lock | A loop stalled for longer than a wait bound answers 503 where it used to block; not seen on hardware yet (no [HW] run) |
| `/status` reads a snapshot published once per loop pass | Its values can be one loop pass old; the API contract does not promise more |
| Upload notice hold | The notice stays while the upload still moves (`upload_moves`), as the global lock did implicitly; [HW] unverified |
| Collapse now runs over several loop passes | A command arriving during the 210 ms collapse is handled before the screen is dark; `setDisplayOn(true)` cancels the transition. [HW] unverified |

## Stage 5 results

| Item | State |
|---|---|
| `components/u8g2`, `U8g2Canvas.*` | Removed (23fe54c). Gate `grep -rn "u8g2\|U8g2" firmware/ build.sh` (outside `managed_components/`) is empty |
| `components/ricmoo_qrcode`, `espressif/qrcode` | Removed; `dependencies.lock` regenerated by the build. QR codes are `lv_qrcode` |
| `check_layers.py` blocking | Done: `--strict` in `build.sh` and CI |
| README, `build.sh`, CI comments | Updated (LVGL in the credits; U8g2 and the QR libraries out) |
| `Touch349Ui.cpp`, the `vfd::` drawing API, remaining `ClockFaces.cpp`, the legacy bridge, `boards/touch349/` as a directory | **Done.** Bridge 26af720 (Degraded native, 737b940), `ClockFaces` 02d554e, `vfd::` kit f1c5dfe (scenes draw through `ui/fx/canvas`), `boards/touch349` moved to `main/board` (2b8f4ae) and dissolved (521ddef), `Touch349Ui.cpp` 898d1a4 |
| `Mode::AquariumNight`, `/page aquarium-night` | Kept (not declared dead by the owner) |
| No `theme::current`/theme ids in `ui/screens`, `ui/components` | **Done.** The theme reaches every screen and overlay as a parameter (`screens::setTheme(const ThemeDef &)`, 8f841e0); what the screens did per theme is data in `ThemeDef.looks` (`theme_def.h` `Looks`: clock, timer, weather, menu, scene, runner, radio, blackjack; d98579f, 83208fa). Enforced by `check_layers.py --strict` (3416753; an injected `theme::currentId()` fails with exit 1). [HOST] pixel identity: `tools/ui_render/render.sh` (1e9f69d) renders 190 frames (every screen and state in the four themes and a switch back) with LVGL built from the firmware's sdkconfig; all 190 hashes identical before and after each of these commits |
| Size vs baseline | App image 0x1eb530 (end of the stage 4 work above) -> 0x1eb6d0 (+416 B: the looks tables) -> 0x1ec0e0 at 521ddef (+2 576 B over the rest of stage 5); 0x1fcb80 before 3e, 0x1ea200 at its end. Build 0 warnings, `check_layers.py` 0 violations |
| [HW] smoke: every page once in one theme | **Done** at 521ddef, 2026-12-30: `tools/hil/capture_screens.py --themes atari`, 93 captures, 0 failures, every page, app, settings item, sky and the message page drawn as in the stage 0 set (inspected; menu-05 and menu-11 show the owner's city and network and stay out of the repository) |

### Stages 4 and 5: the board code dissolved [HOST]

`Touch349Board`, `Touch349Power.cpp`, `Touch349Ui.cpp`, `main/pages` and `core/Board.h` are gone; what they did is in
the layers of `02` section 2:

| Was | Now |
|---|---|
| Pins, buses, panel and touch bring-up, revision, init order | `hal/board` (0236cd8) |
| Screen off/on with its timing, brightness (NVS `rlcd/bright`), dimming, the level overlay's time | `app::display` in `app/display_policy` (521ddef) |
| Button sampling and responses | `app::keys` in `app/buttons` (521ddef) |
| Night sleep, cut-off, the last input time | `app::Power`, one instance `app::power()` (521ddef) |
| CRT collapse/unfold frames, their buffer | `ui/runtime/transition.cpp` over `ui/fx/crt_transition` (521ddef) |
| Touch polling, swallowing the touch that woke the screen | `ui::pollTouch` in `ui/runtime` (521ddef) |
| Gestures to the pages, `/cmd touch` | `ui/screens/input` (521ddef) |
| Which screen shows the page, notices, setup, Degraded | `ui/screens/render` (898d1a4) |
| System pages' views | `model` (`statusView`, `infoView`, `messageView`, `setupView`; 37037e6) |
| Theme in use, per-theme art | `ui/theme` (`use`/`inUse`), `ui/scenes/page_art` (d685ce4) |
| `DateTime`, loop wake-up | `core/DateTime.h`, `core/Loop.h` (`Loop_Wake`, `Loop_WakeFromIsr`) |
| `/status` extras, `/settings` page | `DeviceApi::statusExtra`, `DeviceApi::settingsPage` |
| Start-up order and the host tables (`app::display::Host`, `app::keys::Host`, `app::PowerHost`, `ui::screens::Panel`) | `main/device_host.cpp`; `main/` holds only wiring (`main.cpp`, `device_api.cpp`, `device_host.cpp`, `model_host.cpp`, `scene_host.cpp`) |

Checked at 521ddef: build 0 warnings; `check_layers.py --strict` 0 violations, no unlayered files; all CI host test
steps pass locally; `check_i18n.py` 0 errors (282 keys); `check_nvs_keys.py` matches the freeze (28 keys in 9
namespaces + plog). The moved code keeps its order and timings (collapse 10 frames at 21 ms, fade 100 ms, level overlay
1.5 s, touch poll 30 ms, loop idle at most 50 ms). Not checked on hardware: every [HW] item of stages 4 and 5 is open.

### [HW] smoke at 521ddef (2026-12-30)

Board V2 (`v2 te=18`), USB powered, app 521ddef flashed with `app-flash`, home Wi-Fi (RSSI -28 dBm), HIL lock held.

| Check | Result |
|---|---|
| Boot | Up in about 9 s, no panic; `Core dump data check failed` at boot predates this work (an empty core dump partition) |
| Wi-Fi | The 2026-12-29 outage was the router: the board joined a phone hotspot through Improv over USB (auth, association, DHCP; weather, NTP and the update check worked) and the home network after the owner reset the router. NVS backed up before and written back after, read back identical |
| Every screen, one theme (atari) | 93 captures, 0 failures (`capture_screens.py`) |
| `/image` then `/screen` | 220 160 B back, byte-identical to the frame sent; a short upload answers 400 |
| Concurrent HTTP on an animated page (aquarium): 8 `/screen`, 40 `/status`, 40 `/cmd state`, 40 `/page` switches, four clients at once, twice | 256/256 answered 200, no reset; `/status` p50 0.13 s, `/screen` p50 2.1–2.2 s (max 16 s when queued behind other `/screen`s); with six clients and a 10 s client timeout requests time out while `/screen`s queue (one HTTP task), the board stays up |
| `/display` 0 then 1 on the aquarium | No frame rendered, composed or pushed in 11 s off; frames resume after on |
| `/brightness` 50, 80 | Applied and read back |
| Radio, station 5, with page switches and three `/screen` reads | Plays; underruns 0, dry 0 |
| Memory | PSRAM free 6 459 616 B after all pages were visited, unchanged over a second load run (one-time caches, no leak). Internal heap minimum 13 248 B while the radio played and `/screen` ran (17 672 B without the radio); main task stack 2 064 B free |
| PWR tap off/on, touch on the dark screen, BOOT presses (owner at the board) | All three as specified: the CRT transition both ways, the touch only wakes, BOOT steps the brightness with the level overlay |
| Night sleep (temporary settings: custom window of 6 min starting now, `sleep=2` so USB does not block, `sleep_after=30`; the owner's settings saved before and written back after, read back identical) | Power log: `NightStart` and `SleepEnter` 10:03:04; `SleepExit` 10:08:00 with cause Policy (end of the night), 295 s asleep, 10 timer steps, 0 stray wake-ups; `NightEnd`; no reset. HTTP answered again 12 s after the exit |
| HTTP latency late in the run | `/status` p50 0.9 s (0.13 s earlier, 0.04 s on a quiet board) and about 15–50 % ping loss, the same after the sleep and after a fresh boot, at the same RSSI (-28 dBm): the link, not the sleep. Not investigated further (router reset an hour before; the owner's phone hotspot was on the same channel 1) |
| Owner's state after the run | Theme atari, page clock, station 5, radio off, volume 100, brightness 80 (the BOOT test had left 75), settings as before |

Seen and not changed: `/page aquarium-night` shows the clock. `AquariumNight` has never had a screen (the stage 0
capture was blank, the native fall-back is the clock); the name stays until the owner declares it dead.

Open, all [CLOSURE] (stage 6): night sleep on battery and left by touch, PWR and BOOT, with Wi-Fi back; alarm and timer
with the screen off; OTA and asset upload frame cadence (not on the owner's board without consent).

### Regressions and risks after stage 5

| Item | State |
|---|---|
| The device's behaviour was moved, not rewritten | [HW] at 521ddef covers HTTP, pages, `/display` off/on, brightness, PWR tap with the transition, touch wake, BOOT steps and a night sleep left by the clock. Night sleep left by touch or a button, and on battery, is [CLOSURE] |
| `/brightness` and `/display` never answer "unsupported" any more | The 3.49 always had both controls; the `-1` path existed only for a board without them |
| A frame buffer that does not fit at boot | Same as before: logged, and nothing after it is started (`deviceBegin` returns false) |

## Stage 6 results (in progress)

Firmware: main at cd02498 (`build/phosphor.bin`, md5 `10d3173a…`, rebuilt from the tree with no change), board V2,
USB, theme atari, brightness 80, radio off unless stated.

### Final acceptance checks [HOST]

| Check | Result |
|---|---|
| No u8g2 anywhere outside `managed_components` | Done: no hits |
| No theme ids or `theme::current` in `ui/screens`, `ui/components` | Done: no hits; the per-theme choices are `ThemeDef.looks` data |
| No LVGL in `app/`, `model/`, `core/`, `hal/` | Done: only comments and the `/diag` key `"lvgl"` |
| No effect implemented in a screen file (`sinf`, `cosf`, random sources in `ui/screens`) | Done: no hits |
| `tools/check_layers.py` | 0 violations, 0 unlayered files |
| `tools/check_i18n.py`, `tools/check_nvs_keys.py` | 282 keys in PL and TR, 0 errors (11 warnings, as before); NVS keys match the freeze |
| CI on the merged head | Green (PR 5 head 2e0860e, squash cd02498) |
| A fifth theme touches only `ui/theme/` | Done, in a throwaway copy (not committed): `themes/test5.cpp` (a copy of atari with another accent and key `test5`), plus `Id::Test5`, `COUNT = 5` and one entry in `DEFS` (`theme_def.h`, `theme.cpp`). It built with 0 errors (app 0x1ea970). Not flashed. Caveat: the pixel scenes (`ui/scenes/look.h` `Machine`, `look.cpp`) still branch on the four machines and fall back to the VFD look for an unknown id; a fifth theme's scenes would need entries there (`ui/scenes`, not `ui/screens`) |

### Per page at cd02498 [HW] V2

Same method as stage 0 (`POST /page`, 2 s, one 10 s `/diag` window). The meaning of `render` changed in stage 2: it is
now the LVGL refresh of native objects, and the scene drawing is `compose`; the stage 0 render was the whole legacy
page, so compare the main task CPU, not the render column alone.

| page | fps 0 → 6 | wakes/s 0 → 6 | render max ms (6) | compose max ms (6) | push last ms 0 → 6 | main task CPU % 0 → 6 |
|---|---|---|---|---|---|---|
| clock | 2.0 → 2.0 | 20.5 → 18.2 | 11.2 | 33.4 | 14.2 → 13.9 | 3.5 → 5.9 |
| info | 0.9 → 1.0 | 19.3 → 19.6 | 2.4 | 3.1 | 13.9 → 13.8 | 1.9 → 1.2 |
| aquarium | 20.0 → 19.9 | 20.1 → 20.1 | 15.9 | 5.2 | 14.0 → 14.3 | 27.9 → 32.5 |
| fire | 19.9 → 20.0 | 20.0 → 20.0 | 23.7 | 4.0 | 13.7 → 14.8 | 29.0 → 32.6 |
| snow | 20.0 → 20.1 | 20.1 → 20.1 | 14.5 | 4.0 | 14.6 → 14.5 | 26.3 → 29.6 |
| sea | 19.9 → 20.0 | 20.0 → 20.0 | 22.3 | 4.3 | 14.7 → 15.2 | 29.7 → 33.4 |
| lava | 18.8 → 20.0 | 18.8 → 20.0 | 35.9 | 2.0 | 14.4 → 14.7 | 47.6 → 47.1 |
| wave | 20.0 → 20.0 | 20.1 → 20.0 | 27.4 | 6.2 | 15.1 → 14.2 | 37.0 → 40.5 |
| weather (atari, still sky) | 16.5 → 16.6 | 16.6 → **33.2** | 0.8 | 0.0 | 17.9 → 14.9 | 22.1 → 1.2 |
| radio (radio off) | 19.9 → 20.0 | 20.0 → 20.1 | 1.2 | 0.0 | 18.2 → 13.7 | 22.4 → 1.3 |
| timer | 2.5 → 2.5 | 22.0 → 20.1 | 0.4 | 0.0 | 14.4 → 14.0 | 4.5 → 0.4 |
| hourglass | 19.7 → 19.9 | 19.8 → 20.1 | 14.6 | 1.1 | 14.4 → 14.1 | 23.0 → 25.0 |
| settings | 1.0 → 1.0 | 20.3 → 20.0 | 0.4 | 0.0 | 14.0 → 14.1 | 1.2 → 0.4 |
| tools | 0.0 → 0.0 | 20.0 → 20.0 | 0.0 | 0.0 | 14.4 → 14.6 | 0.1 → 0.4 |
| play | 0.0 → 0.0 | 20.0 → 20.1 | 0.0 | 0.0 | 14.6 → 14.4 | 0.1 → 0.4 |

The ambient scenes cost 2-5 points of main task CPU more than stage 0 (lava and wave reach 20 fps again, stage 1 lost
frames there); the native pages cost far less. **Weather wakes the loop 33.2 times a second against 16.6** (repeated:
33.1 and 33.3), above the closure bound of baseline + 10 %. It draws nothing (pushes 0/s, CPU 1.2 %), so the cost is
wake-ups, not work. Hypothesis, not yet verified: the page's 60 ms frame period and the 50 ms idle cap
(`LOOP_IDLE_MS`, `main/device_host.cpp`) both set the loop's wait (`main/main.cpp`), so a frame period that is not a
multiple of 50 ms wakes twice per frame. Open; to be fixed and measured in stage 6.

Memory after the run (clock page, radio off): internal free 57 232 B, internal minimum since boot 28 148 B (stage 0:
38 940 after a radio run; not the same history, so not comparable), largest internal block 31 744 B (stage 0: 31 744),
PSRAM free 7 127 992 B (stage 0: 7 149 520), LVGL heap used 7 564 B (peak 39 480 B). Stack free: main 2 048 B (stage 0:
5 952), radio 4 612 (4 600), radio_net 3 900 (3 980), httpd 6 912.

### Build size [HOST]

| | audit/after | stage 1 | stage 6 (cd02498) |
|---|---|---|---|
| phosphor.bin | 1 779 072 | 2 047 040 | 2 015 456 (44 % of the 4.5 MB app slot) |
| Flash code (.text) | 1 152 940 | 1 398 620 | 1 446 016 |
| Flash data (.rodata) | 500 008 | 522 076 | 442 016 |
| DIRAM used | 205 479 | 208 239 | 214 911 (.bss 104 112, .data 26 800) |
| IRAM | 16 384 (full) | 16 384 (full) | 16 384 (full) |

For reference, e6e1add (before stages 4-5) built to 2 008 464 B with the same sdkconfig.

### HTTP latency: e6e1add against cd02498 [HW] V2

`/status` 40 times at 1 s intervals and 30 pings, 75 s after each flash, two interleaved rounds, same position, RSSI
-26/-27:

| round | firmware | /status p50 / p90 / max s | ping avg ms | notes |
|---|---|---|---|---|
| 1 | e6e1add | 3.09 / 3.09 / 6.01 | 268 | 35 of 40 requests timed out (6 s) |
| 1 | cd02498 | 0.91 / 1.40 / 1.92 | 522 | 40/40 |
| 2 | e6e1add | 0.43 / 0.64 / 1.12 | 167 | 40/40 |
| 2 | cd02498 | 0.40 / 1.23 / 1.71 | 277 | 40/40 |

The firmware does not decide it: the same build moves from 0.9 to 0.4 s p50 between rounds, and the old build had the
worst round. Ping times of 170-520 ms on a -27 dBm link point at the radio link or the AP; earlier today on the same
board `/status` took 0.04 s. `/screen` (220 KB) went from 25-90 KB/s around 11:30 to 170-340 KB/s at 11:40-11:50.
Verified: no difference between the versions beyond the link's own spread. Not verified: the cause on the link side.

### Radio during the link problem [HW] V2

At 11:20, with the slow link, station 5 rebuffered every few seconds: `dry` rose from 29 to 43 in 50 s, underruns 0
(the stream starved, the I2S output did not). Earlier the same day (the 521ddef smoke) and at 11:46 on e6e1add with
the faster link, `dry` stayed 0 over 3 minutes. The A/B on the radio was stopped before the cd02498 rounds finished,
at the owner's request (the test turned the volume up). Open: repeat at volume 0.

### Functional items done over HTTP [HW] V2

| Item | Result |
|---|---|
| Gestures (`/cmd touch`) | Clock → left → radio, → right → clock, → right → settings, ← back to clock; swipe down on the clock: volume 100 → 90, up → 100; tap on the first Tools tile opens it, a side swipe returns to Tools; in the runner a press and release changes the frame and a side swipe leaves to Play |
| `/text` in Polish and Turkish | Title and a long body with ą ć ę ł ń ó ś ź ż, İ ı ğ ü ş ö ç wrap over three lines with every letter (`/screen` capture checked) |
| Theme switch while the radio plays | 12 switches through the four themes and one from the settings page with station 5 playing; no reset, underruns 0, LVGL heap back to 14 268 B used. The stream rebuffered during it (`dry` 7 → 26; the link problem above), so audio continuity under theme switches is not proven by this run |
