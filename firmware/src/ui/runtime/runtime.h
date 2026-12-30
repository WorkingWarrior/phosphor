#pragma once
// LVGL runtime (GUI refactor stage 1, architecture/gui-lvgl/03-migration-roadmap.md; contract in
// 02-target-architecture.md sections 4 and 7).
//
// LVGL runs in the main loop task only: no LVGL task, no OS layer, no tick timer (the tick reads esp_timer). One
// display in DIRECT mode over one 640x172 RGB565 frame buffer in PSRAM; when a refresh ends, the whole frame goes to
// the panel through hal::display. The display's refresh timer is deleted: a frame is drawn when a native screen
// changed (commit, run), synchronously, so nothing wakes the loop while nothing changed. One pointer input in event
// mode: the loop hands it a touch sample when there is one; no input timer either.
//
// The display's one screen holds the native layer (every page is a native screen, ui/screens); nothing on it is
// clickable, so press, move and release land on the screen and go back to the board's touch handling (gesture
// classification). The legacy bridge (an image of a picture the board drew) is gone (stage 5).
#include <cstdint>

struct _lv_obj_t;  // lvgl.h (lv_obj_t)

namespace ui {

constexpr int W = 640, H = 172;

struct Hooks {
  // Touch events of the screen. ms: the time of the sample (synthetic ones from /cmd touch carry their own).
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
// isOwner, ready, faulted, frame, suspend, resume and touchInject may be called from any task.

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
// Degraded only: sends a finished 640x172 RGB565 picture to the panel, now. The picture must stay unchanged until the
// next present. While LVGL runs it is ignored (logged once): every page is a native screen.
void present(const uint16_t *landscape);
// Once every loop pass: touches injected by /cmd, a frame owed to the panel. Every frame goes to the panel under one
// policy whatever asked for it (a refresh or this retry): after a failure at most one attempt per pass, a 1 s back-off
// after three in a row, nothing while the panel is inactive. Returns how long the loop may sleep as far as the UI is
// concerned (UINT32_MAX: no limit). frame_ms: the page redraws (and commits) on its own every frame_ms; what LVGL's
// timers change meanwhile (a scrolling label) waits for that frame, so each frame is one transfer to the panel, and
// the loop does not wake for those timers between frames. 0: changes are drawn at once.
uint32_t run(int64_t now_ms, uint32_t frame_ms = 0);
// Display off / on (the board's setDisplayOn, any task). While suspended the UI does no LVGL work of its own: run()
// skips LVGL's timers and refreshes, commit() draws nothing, and no frame goes to the panel. What was invalidated
// meanwhile stays invalid; the frame buffer (DIRECT mode) still holds the last frame, so resume() needs no full
// redraw: the next commit() or refresh draws only what changed. resume() also clears the failure count and back-off.
void suspend();
void resume();
// The display stopped for good (hal::display PushResult::Faulted): the caller restarts the board.
bool faulted();
// The last completed frame (what the board composed, overlays included, transitions never), or nullptr before the
// first. The pixels are stable only in the loop itself (GET /screen copies them there, through DeviceApi's queue).
const uint16_t *frame();

// Native screens (GUI refactor stage 2; 02-target-architecture.md 4.8): LVGL screens live in one layer on the
// display's one screen, overlays on LVGL's top layer. nullptr in Degraded (no LVGL: the board draws plain pages into
// its canvas, ui/screens/degraded). Their objects are not clickable, so touches still reach the screen's handlers (the
// board's gesture classifier).
_lv_obj_t *nativeLayer();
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

// The glass (hal/touch.h), read every TOUCH_POLL_MS while a finger is down or the controller signalled, into the
// pointer input (touchSample). screen_on false: a touch only wakes the screen (wake) and its release is no gesture.
// down: a finger is on the glass (an input, for the night sleep's idle time).
constexpr int TOUCH_POLL_MS = 30;
struct TouchPoll {
  bool down = false;
  bool wake = false;
};
TouchPoll pollTouch(int64_t now_ms, bool screen_on);
bool touching();
void touchWoke();  // the touch that ended a night sleep is down and must do nothing else
uint32_t touchWaitMs(int64_t now_ms, uint32_t wait);  // wait, cut to the next read while one is worthwhile

// The screen's power transitions (ui/fx/crt_transition), straight to the panel: they are not the UI's frames (/screen
// never shows them). transition.cpp.
bool transitionsBegin();  // the transition frame buffer (PSRAM); false: out of memory
// Off: the picture on the panel (frame()) collapses, a frame every FRAME_MS from collapsePump. False when there is
// nothing to collapse (no picture yet, no memory for its copy).
bool collapseBegin(int64_t now_ms);
bool collapsePump(int64_t now_ms);  // the next frame when due; true once the last one is sent
bool collapsing();
int64_t collapseDue();
void collapseStop();  // the screen came back on: the collapse stops where it is
// On, in Degraded (a picture sent as it is): the unfold into picture, played now; light(ms) brings the backlight up
// with its light frame. Without the frame buffer only light(0).
void unfold(const uint16_t *picture, void (*light)(uint32_t ms));

}  // namespace ui
