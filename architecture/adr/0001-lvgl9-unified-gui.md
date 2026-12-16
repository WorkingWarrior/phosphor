# ADR 0001: One LVGL 9 GUI, themes as style data

- Status: accepted (decisions 1-6 by the project owner, 2026-12-16; decisions 7-10 derived from the code and accepted by
  the owner in the review of PR #2, with the corrections recorded here)
- Base commit: `d49e57c`
- Detail: `architecture/gui-lvgl/`

## Context

Phosphor's presentation is a hand-written software renderer (`gadget/Vfd.*`, `gadget/Px.*`) plus U8g2 for a few system
pages (`Touch349Ui.cpp`). The VFD, C64-style, Amiga-style and 2600-style looks are implemented as separate drawing paths
per page (`ClockFaces.cpp`, `WeatherFaces.cpp`, `TimerFaces.cpp`, `MachineDigits.cpp`, and `theme::current()` branches in
19 files, see `gui-lvgl/01-audit.md`). Application logic (alarm, egg timer, page ring, hints, dimming), presentation
state, layout, styling, rasterisation and hardware control are mixed in `Gadget.cpp` and `Touch349Board.*`.

## Decisions (owner, final)

1. LVGL 9 is the single GUI engine.
2. Native ESP-IDF 6.1; no Arduino.
3. U8g2 is removed from the project.
4. LovyanGFX is not introduced.
5. No per-theme renderers: every functional screen has one implementation; themes are style data.
6. The existing `esp_lcd` backend (vendored AXS15231B driver, QSPI, chunked DMA push) is kept where it is correct.
   All product functionality and the character of every existing theme are preserved.

No comparative evaluation of graphics libraries is to be made; measurements validate and tune the new architecture.

## Decisions derived from the code

7. **LVGL runs in the existing main loop task** (`main/main.cpp`, core 1), not in a task of its own and not through
   `esp_lvgl_port`. That task already owns all drawing and sleeps on `ulTaskNotifyTake` until an interrupt, a request
   or the next frame wakes it. `esp_lvgl_port` would add a second task, a second lock and a periodic tick timer. The
   global `http::lock()` that today serialises HTTP handlers with this task is transitional: it is replaced by bounded
   command queues, published snapshots and explicit buffer hand-off (`02-target-architecture.md` 4.2, 4.4), so no
   request or upload can stall the GUI.
8. **Full-frame direct rendering.** Established fact: the **vendored driver** in QSPI mode sends no RASET and starts a
   frame with RAMWR only when `y_start == 0`, RAMWRC otherwise (`ExternLib/axs15231b/esp_lcd_axs15231b.c`,
   `panel_axs15231b_draw_bitmap`) [CODE]; with this driver the panel must be written as whole frames from native row 0.
   Not established: whether the **AXS15231B controller** itself rejects row windows over QSPI. Its datasheet (V0.5,
   §3.2.2.8, p. 22, in the project files) documents RASET (2Bh) without a QSPI exception on a first reading, and
   partial windows have not been tried on this panel. The decision does not depend on that question: LVGL renders in
   `LV_DISPLAY_RENDER_MODE_DIRECT` into one 640x172 RGB565 buffer in PSRAM, and the flush callback, on the last area of
   a refresh, rotates and pushes the whole frame through the existing double DMA chunk path (`Touch349Board::push`).
   The full frame buffer is also what `/screen` and the CRT transitions need. Partial panel updates are not a goal of
   this refactor and no separate optimisation project is started for them.
9. **LVGL heap in PSRAM.** `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=4096` sends every allocation under 4 KB to internal
   RAM; LVGL objects are small and numerous. LVGL uses a custom allocator on `heap_caps_*(MALLOC_CAP_SPIRAM)`, or its
   built-in TLSF pool allocated once in PSRAM, so the GUI does not consume the ~47 KB of internal RAM that Wi-Fi, TLS
   and the audio path need (audit R-01).
10. **Theme-specific rendering lives in shared effects and custom widgets** (dot-matrix text with ghosts and halo,
    7-segment digits, indexed pixel surfaces with palette mapping and dithering, retro pictures from the asset pack).
    Screens refer to semantic style roles and layout slots, never to theme ids.

## Consequences

- `Vfd.*`, `Px.*` drawing entry points, `ClockFaces.cpp`, `WeatherFaces.cpp`, `TimerFaces.cpp`, `MachineDigits.cpp`,
  `U8g2Canvas.*`, `Touch349Ui.cpp` and `components/u8g2` are removed by the end of the migration; their pixel
  algorithms move into effects and widgets.
- The HTTP API (`/status` mode names, `/page`, `/cmd`, `/screen`, `/text`, `/image`) and the NVS and settings formats
  are product contracts and stay compatible. `core/DeviceApi.h` replaces the presentation members of `Board`; it is
  implemented in the composition root (`firmware/main/`), not in the application core.
- `GET /screen` keeps working because the full frame exists in PSRAM (semantics in `02-target-architecture.md` 4.6).
- A temporary period exists where legacy pages are hosted inside LVGL as a canvas screen; it ends before U8g2 removal.
