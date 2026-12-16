# 04 · Execution prompt for Claude Code

Copy everything below the line into a new Claude Code session opened in a clone of `WorkingWarrior/phosphor`. It
starts the implementation with stages 0 and 1 and stops at their continue gates. Later stages use the same prompt with
the "Scope of this session" section replaced.

---

You are implementing the GUI refactor of Phosphor, ESP-IDF 6.1 firmware for the Waveshare ESP32-S3-Touch-LCD-3.49
(640x172 landscape bar, AXS15231B QSPI panel, ESP32-S3R8 with 8 MB PSRAM). The refactor replaces a hand-written
renderer, U8g2 and per-theme screen renderers with one LVGL 9 GUI whose themes are style data.

## Read first (in this order, before changing anything)

1. `architecture/README.md` — document map and evidence labels.
2. `architecture/adr/0001-lvgl9-unified-gui.md` — decisions. Decisions 1-6 are final: LVGL 9, native ESP-IDF 6.1, no
   Arduino, U8g2 removed, no LovyanGFX, no per-theme renderers, keep the `esp_lcd` backend. Do not re-evaluate them and do
   not write comparisons of graphics libraries.
3. `architecture/gui-lvgl/01-audit.md` — what exists, with file references and verdicts.
4. `architecture/gui-lvgl/02-target-architecture.md` — layers, dependency rules, directory layout, contracts,
   concurrency, buffer ownership, lifecycle.
5. `architecture/gui-lvgl/03-migration-roadmap.md` — gates, stages, compatibility contract, test plan.
6. `audit/AUDYT-phosphor-idf.md` (Polish) — earlier audit; its fixes are in place, do not undo them.
7. `README.md` "Building it yourself" and "HTTP API", `build.sh`, `.github/workflows/build.yml`.

Then verify that the code still matches the audit (file names, line references, function names). If it does not,
trust the code, note the difference, and update the affected document in the same pull request.

## Scope of this session: stages 0 and 1

Implement stage 0 and stage 1 of `03-migration-roadmap.md` exactly as written there:

- Stage 0: reference capture script (`tools/hil/capture_screens.py`), permanent instrumentation behind a new
  `GET /diag` (frame render/push time, loop wake-ups/s, fps, radio I2S underruns and ring minimum fill, heap
  free/min/largest for internal and PSRAM, stack high-water marks, run-time stats), gesture classifier extracted into a
  pure function with host tests encoding today's thresholds, NVS key freeze host test, `tools/check_layers.py` in
  report-only mode. No visible behaviour change.
- Stage 1: `lvgl/lvgl ~9.6.0` from the Espressif registry (pinned in `dependencies.lock`), configured with
  `CONFIG_LV_*` in `sdkconfig.defaults`; LVGL heap in PSRAM through a custom allocator or a PSRAM-allocated TLSF pool;
  `lv_tick_set_cb` on `esp_timer_get_time()`; `hal/display` and `hal/touch` extracted from `Touch349Board`; in the same
  step the DMA ownership fix F-07 (`01-audit.md` 5a, `02-target-architecture.md` 4.1: per-chunk ownership, no reuse
  after a timeout without confirmed completion or successful recovery, error propagation from the vendored
  `draw_bitmap` as a documented local patch, `PushResult`); LVGL display in `LV_DISPLAY_RENDER_MODE_DIRECT` with one
  640x172 RGB565 PSRAM frame buffer, flushing the whole frame on the last area, always calling
  `lv_display_flush_ready()` and re-pushing after a failed transfer (`02` 4.8); pointer input device in
  `LV_INDEV_MODE_EVENT` read by the main loop when `hal::touch::wanted()`; the legacy bridge screen; `GET /screen` from
  the LVGL frame buffer with the semantics of `02` 4.6; the four verifications listed in stage 1 item 5.

Out of scope now: theme data, custom widgets, new screens, the cross-task fixes F-01 to F-06 (stage 2), removal of
`http::lock` and `DeviceApi` (stage 4), removal of U8g2 (stage 5).

## Invariants you must keep

- LVGL is called only from the main loop task (`main/main.cpp`). HTTP handlers, service tasks and ISRs never call
  LVGL. During stages 1-3 handlers still run under the transitional global `http::lock()`; do not build anything new
  on that lock: new cross-task paths use the mechanisms of `02` 4.2 (atomics with release/acquire, seqlock or short
  critical sections for small snapshots, mutex-guarded immutable snapshots, bounded queues with task notifications,
  explicit buffer ownership tokens). `volatile` is not a synchronisation mechanism.
- No `esp_lvgl_port`, no LVGL task, no periodic LVGL tick timer, no new polling. Idle wake-ups must not exceed the
  stage-0 baseline by more than 10 % (verified for closure).
- With the current vendored driver the panel accepts only whole frames from native row 0 over QSPI (no RASET). Never
  flush partial areas. Do not start work on partial updates.
- Only the two internal `MALLOC_CAP_DMA` chunks are handed to DMA. A chunk belongs to the driver from a successful
  `esp_lcd_panel_draw_bitmap` until its completion callback; a wait timeout does not give it back. The frame buffer is
  PSRAM and CPU-read only.
- LVGL allocations must not land in internal RAM (`SPIRAM_MALLOC_ALWAYSINTERNAL=4096` would put small ones there).
- No LVGL style, font, image source or cache entry is freed or modified while an object still refers to it (`02` 5.5).
- The application core (`app/`) never includes `model/` or `ui/`. Code that needs both (for example `DeviceApi`)
  belongs in the composition root `firmware/main/`.
- HTTP API, NVS namespaces/keys, `settings.txt` format, partition table and asset pack format stay compatible.
- Product behaviour stays: gestures and thresholds, buttons, ring, hints, alarm, timers, dimming, night sleep,
  transitions, every theme's character (not pixel identity: justified layout changes are allowed and listed in
  `visual-changes.md` from stage 3 on).
- Do not weaken asserts, disable checks, delete diagnostics or skip tests to make something pass.

## Working rules

- Branch from `main` (or the branch you are told to use); one pull request per stage, small reviewable commits,
  English commit messages and code comments. The repository's comment style is full sentences explaining why.
- Verify your environment before relying on it: `idf.py --version` must report ESP-IDF v6.1 (target `esp32s3`). If
  ESP-IDF 6.1 is not available, say so; do not substitute another version, and do not claim a build you did not run.
  Host tests need only `g++` and `python3` (see the "Host tests" step of `build.yml`).
- Run after every meaningful change: the host tests from `build.yml`, your new host tests, `python3 tools/check_i18n.py`,
  `python3 tools/check_layout.py`, and `./build.sh` when ESP-IDF is available. Record `idf.py size` output.
- Gates (`03-migration-roadmap.md`, "Gates"): to move on you need the build, all host tests and the checks to pass, plus
  the stage's short smoke test on the board *if a board is available*. Long runs, detailed measurements and the full
  visual review belong to the closure gate and do not block the next stage. No board available means the hardware items
  are **not executed** (list them with how to run them) and you continue implementing.
- Hardware steps (flash, captures, measurements) run only on a board whose exclusive use you have established through
  the local harness's lock. Without safe exclusive access, defer the step and report it.
- Label every result: **[HOST]**, **[HW] (V2 or V1)**, or not executed. Never present a host result or a reasoned
  expectation as a hardware measurement. Never report an unexecuted test as passed.
- If something in the design does not survive contact with the code or with LVGL 9.6 (for example the refresh timer
  keeps waking the loop, or a swipe also produces a click), investigate the root cause, apply the fallback the design
  names, and record the finding in the design document. Escalate only changes to architecture, public contracts or
  scope.
- Preserve unrelated work and user changes. No destructive git operations.

## Done for this session

The continue gates of stages 0 and 1 in `03-migration-roadmap.md` are met. Hardware smoke items and [CLOSURE] items
that could not be run are listed with the reason (for example "[HW] not executed: no board in this environment") and
the exact steps to run them. Report:

1. What was implemented, with commit ids and the pull request link.
2. Host results (commands and pass/fail), build result and size delta versus `audit/after/summary.txt`.
3. Hardware results with board revision, or the exact list of hardware steps still to run.
4. Measured numbers next to the stage-0 baseline; no estimates presented as measurements.
5. Deviations from the design and the document updates made for them.
6. Remaining risks and the next stage's first steps.
