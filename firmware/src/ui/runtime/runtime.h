#pragma once
// LVGL runtime (GUI refactor stage 1, architecture/gui-lvgl/03-migration-roadmap.md; contract in
// 02-target-architecture.md sections 4 and 7).
//
// LVGL runs in the main loop task only: no LVGL task, no OS layer, no tick timer (the tick reads esp_timer). One
// display in DIRECT mode over one 640x172 RGB565 frame buffer in PSRAM; when a refresh ends, the whole frame goes to
// the panel through hal::display. The display's refresh timer is deleted: a picture is drawn when the board presents
// one (present), synchronously, so nothing wakes the loop while nothing changed. One pointer input in event mode:
// the loop hands it a touch sample when there is one; no input timer either.
//
// Stage 1 has one screen, the legacy bridge: an image of the picture the board drew (its U8g2 / RGB565 canvas, the
// brightness overlay over it, or a pushed image). Its press, move and release events go back to the board's touch
// handling (gesture classification and the legacy touch sinks).
#include <cstdint>

struct _lv_obj_t;  // lvgl.h (lv_obj_t)

namespace ui {

constexpr int W = 640, H = 172;

struct Hooks {
  // Touch events of the bridge screen. ms: the time of the sample (synthetic ones from /cmd touch carry their own).
  void (*down)(int x, int y, int64_t ms);
  void (*move)(int x, int y, int64_t ms);
  void (*up)(int x, int y, int64_t ms);
  // Every attempt to send a frame to the panel: how long it took, whether it arrived whole.
  void (*pushed)(uint32_t us, bool ok);
  // Every LVGL refresh: how long the drawing into the frame buffer took, the push it triggered excluded.
  void (*composed)(uint32_t us);
};

// Threads: LVGL and this runtime belong to the task that calls init() (the main loop task; setup() runs in it).
// present, run, touchSample and touchCancel assert that (a call from another task stops the board with a core dump).
// isOwner, ready, faulted, frame, setPanelActive and touchInject may be called from any task.

// After hal::display::begin. All or nothing: on failure (out of memory) everything LVGL had made is released and the
// runtime runs Degraded for good: present() sends pictures to the panel as they are, touches go straight to the
// hooks, frame() returns the picture last presented. Returns true when LVGL runs.
bool init(const Hooks &hooks);
bool ready();
// LVGL's heap (PSRAM): bytes and blocks held now, the most bytes since boot. Any task.
struct HeapUse { uint32_t used, peak, blocks; };
HeapUse heapUse();
// The caller is the task that owns the UI. Others (HTTP handlers) must not present; they ask the loop to redraw.
bool isOwner();
// Draws a finished 640x172 RGB565 picture through the bridge screen and sends it to the panel, now. The picture must
// stay unchanged until the next present.
void present(const uint16_t *landscape);
// Once every loop pass: touches injected by /cmd, a frame owed to the panel. Every frame goes to the panel under one
// policy whatever asked for it (a refresh or this retry): after a failure at most one attempt per pass, a 1 s back-off
// after three in a row, nothing while the panel is inactive. Returns how long the loop may sleep as far as the UI is
// concerned (UINT32_MAX: no limit). frame_ms: the page redraws (and commits) on its own every frame_ms; what LVGL's
// timers change meanwhile (a scrolling label) waits for that frame, so each frame is one transfer to the panel, and
// the loop does not wake for those timers between frames. 0: changes are drawn at once.
uint32_t run(int64_t now_ms, uint32_t frame_ms = 0);
// Display on / off (the board's setDisplayOn, any task): no frames are sent while off; switching on clears the
// failure count and back-off.
void setPanelActive(bool active);
// The display stopped for good (hal::display PushResult::Faulted): the caller restarts the board.
bool faulted();
// The last completed frame (what the board composed, overlays included, transitions never), or nullptr before the
// first. The pixels are stable only in the loop itself (GET /screen copies them there, through DeviceApi's queue).
const uint16_t *frame();

// Native screens (GUI refactor stage 2; 02-target-architecture.md 4.8): LVGL screens live in one layer above the
// bridge image on the display's one screen, overlays on LVGL's top layer. nullptr in Degraded (no LVGL: the board
// keeps drawing every page into its canvas). Their objects are not clickable, so touches still reach the screen's
// handlers (the board's gesture classifier).
_lv_obj_t *nativeLayer();
// Native (the bridge image hidden) or the bridge (the native layer hidden). present() switches to the bridge.
void showNative(bool on);
// Refreshes now when anything was invalidated (a native screen or an overlay changed); the frame goes to the panel
// under the same policy as a presented one. run() does the same after LVGL's timers (animations).
void commit();

// Hardware touch samples, from the board's input poll (main loop task).
void touchSample(bool down, int x, int y, int64_t ms);
// Abandons the touch in progress: LVGL sees a release, no gesture comes of it (a touch that woke the screen).
void touchCancel();
// A gesture without a finger (/cmd touch, any task): queued for the loop, which feeds it through the same input path
// as a finger. kind: tap, hold, left, right, up, down, press, release. False when the queue is full or kind unknown.
bool touchInject(const char *kind, int x, int y);

}  // namespace ui
