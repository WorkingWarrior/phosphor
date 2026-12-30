#include "runtime.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <cstdlib>
#include <cstring>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "../../hal/display.h"
#include "../../hal/touch.h"
#include "lvgl.h"
#include "lv_mem_psram.h"

namespace ui {

namespace {

constexpr const char *TAG = "ui";
constexpr size_t FB_BYTES = (size_t)W * H * sizeof(uint16_t);
constexpr int RETRIES_BEFORE_BACKOFF = 3;  // a frame that did not reach the panel: re-sent on the next passes
constexpr int64_t RETRY_BACKOFF_MS = 1000;  // then no more often than this
// Synthetic gestures (/cmd touch): far enough past the classifier's thresholds (ui/runtime/gesture.h).
constexpr int INJECT_SWIPE_X = 60, INJECT_SWIPE_Y = 40;
constexpr int64_t INJECT_HOLD_MS = 700;

// The task that called init(): the main loop task (setup() runs in it). Every LVGL call is made from it.
TaskHandle_t owner_ = nullptr;

// Ready: LVGL runs. Degraded: init() failed and released what it had made; pictures go to the panel as they are,
// touches go straight to the hooks, without LVGL. Off: before init().
enum class Mode : uint8_t { Off, Ready, Degraded };
Mode mode_ = Mode::Off;

Hooks hooks_ = {};
lv_display_t *disp_ = nullptr;
lv_indev_t *indev_ = nullptr;
lv_obj_t *native_ = nullptr;  // the layer native screens are made in
bool dirty_ = false;          // something was invalidated since the last refresh
uint16_t *fb_ = nullptr;
// The last completed frame (the LVGL frame buffer, or in Degraded the picture last presented), nullptr before the
// first. Read by /screen from the HTTP task while the loop is held off.
std::atomic<const uint16_t *> shown_{ nullptr };

// Sending frames to the panel: one policy for every source (a refresh, a retry from run()). panel_behind_: the last
// completed frame has not reached the panel whole. After a failure, at most one attempt per loop pass, and no more
// often than RETRY_BACKOFF_MS after RETRIES_BEFORE_BACKOFF failures in a row. Nothing is sent while the panel is
// inactive (display off); a new activation clears the failure count and back-off, and the owed frame (if any) goes
// out on the next attempt.
bool panel_behind_ = false;
int push_fails_ = 0;
int64_t retry_at_ms_ = 0;
uint32_t pass_ = 0, attempt_pass_ = UINT32_MAX;
uint32_t push_us_ = 0;  // push time inside the refresh in progress (not compose time)
std::atomic<bool> panel_active_{ true };
std::atomic<uint32_t> activations_{ 0 };  // bumped by resume(), any task
uint32_t activations_seen_ = 0;

// The pointer's current sample; the input's read callback reports it.
struct Sample {
  bool down;
  int x, y;
  int64_t ms;
};
Sample sample_ = {};
bool pressed_ = false;     // what LVGL last read
bool cancelling_ = false;  // the release being fed abandons the touch

enum class Inject : uint8_t { Tap, Hold, Left, Right, Up, Down, Press, Release };
struct Injected {
  Inject kind;
  int16_t x, y;
};
QueueHandle_t inject_q_ = nullptr;

int64_t nowMs() { return esp_timer_get_time() / 1000; }

uint32_t tick() { return (uint32_t)(esp_timer_get_time() / 1000); }

// Diagnostic assertion: LVGL and this runtime's state belong to the owner task. A call from any other task is a bug
// that could corrupt LVGL; it stops the board with a core dump instead of running on.
void ownerOnly(const char *op)
{
  if (owner_ && xTaskGetCurrentTaskHandle() != owner_) {
    ESP_LOGE(TAG, "%s called from task %s: the UI runtime belongs to task %s", op, pcTaskGetName(nullptr),
             pcTaskGetName(owner_));
    abort();
  }
}

void send(const uint16_t *frame, int64_t now_ms)
{
  int64_t t0 = esp_timer_get_time();
  hal::display::PushResult r = hal::display::push_frame(frame);
  bool ok = r == hal::display::PushResult::Ok;
  uint32_t us = (uint32_t)(esp_timer_get_time() - t0);
  push_us_ += us;
  if (hooks_.pushed) hooks_.pushed(us, ok);
  if (ok) {
    panel_behind_ = false;
    push_fails_ = 0;
    retry_at_ms_ = 0;
    return;
  }
  if (r == hal::display::PushResult::Faulted) {
    ESP_LOGE(TAG, "display faulted");
    panel_behind_ = false;
    return;
  }
  push_fails_++;
  // the back-off counts from the end of the attempt (a failed push can itself take the whole flush timeout)
  retry_at_ms_ = push_fails_ >= RETRIES_BEFORE_BACKOFF ? nowMs() + RETRY_BACKOFF_MS : 0;
  ESP_LOGW(TAG, "frame did not reach the panel (%d)", push_fails_);
}

// The one place a frame is sent from (see panel_behind_).
void pump(int64_t now_ms)
{
  uint32_t act = activations_.load(std::memory_order_acquire);
  if (act != activations_seen_) {
    activations_seen_ = act;  // switched on again: earlier failures no longer count
    push_fails_ = 0;
    retry_at_ms_ = 0;
  }
  const uint16_t *frame = shown_.load(std::memory_order_relaxed);
  if (!panel_behind_ || !frame || hal::display::faulted() || !panel_active_.load(std::memory_order_acquire)) return;
  if (push_fails_ && (attempt_pass_ == pass_ || now_ms < retry_at_ms_)) return;
  attempt_pass_ = pass_;
  send(frame, now_ms);
}

// DIRECT mode: LVGL draws the invalid areas in place in the one frame buffer. Only when the last area of a refresh is
// done is the frame complete; then it goes to the panel whole. flush_ready always, or LVGL would wait for good.
void flush(lv_display_t *disp, const lv_area_t *, uint8_t *)
{
  if (lv_display_flush_is_last(disp)) {
    shown_.store(fb_, std::memory_order_release);
    panel_behind_ = true;
    pump(nowMs());
  }
  lv_display_flush_ready(disp);
}

void readPointer(lv_indev_t *, lv_indev_data_t *data)
{
  data->point.x = sample_.x;
  data->point.y = sample_.y;
  data->state = sample_.down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  data->continue_reading = false;
}

// The screen's touch events (nothing on it is clickable), back to the board's touch handling. CLICKED is not used: the board's gesture
// classifier decides between a tap, a swipe and a hold.
void onScreenEvent(lv_event_t *e)
{
  switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
      if (hooks_.down) hooks_.down(sample_.x, sample_.y, sample_.ms);
      break;
    case LV_EVENT_PRESSING:
      if (hooks_.move) hooks_.move(sample_.x, sample_.y, sample_.ms);
      break;
    case LV_EVENT_RELEASED:
      if (!cancelling_ && hooks_.up) hooks_.up(sample_.x, sample_.y, sample_.ms);
      break;
    default:
      break;
  }
}

void feed(bool down, int x, int y, int64_t ms)
{
  if (mode_ == Mode::Off || (!down && !pressed_)) return;  // nothing new while released
  bool was = pressed_;
  sample_ = { down, x, y, ms };
  pressed_ = down;
  if (mode_ == Mode::Ready) {
    lv_indev_read(indev_);
    return;
  }
  // Degraded: the same edges the screen's events would give.
  if (down && !was && hooks_.down) hooks_.down(x, y, ms);
  else if (down && was && hooks_.move) hooks_.move(x, y, ms);
  else if (!down && !cancelling_ && hooks_.up) hooks_.up(x, y, ms);
}

void psramStep(const char *step, size_t &before);

void refresh()
{
  dirty_ = false;
  if (hal::display::faulted()) return;
  static size_t first_free = 0;
  if (!first_free) first_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  int64_t t0 = esp_timer_get_time();
  push_us_ = 0;
  lv_display_refr_timer(nullptr);  // the refresh timer is deleted: refresh the default (only) display now
  uint32_t us = (uint32_t)(esp_timer_get_time() - t0);
  if (hooks_.composed) hooks_.composed(us > push_us_ ? us - push_us_ : 0);
  if (first_free != SIZE_MAX) {
    psramStep("first frame", first_free);
    first_free = SIZE_MAX;
  }
}

// Boot log of what each step of the start takes from PSRAM (one line per step, once).
void psramStep(const char *step, size_t &before)
{
  size_t now = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  ESP_LOGI(TAG, "psram %-12s -%u B (free %u, lvgl %u B in %u blocks)", step, (unsigned)(before - now), (unsigned)now,
           lv_psram_used(), lv_psram_blocks());
  before = now;
}

bool setupLvgl()
{
  size_t free0 = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  fb_ = (uint16_t *)heap_caps_aligned_calloc(64, 1, FB_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!fb_) return false;
  psramStep("framebuffer", free0);

  lv_init();
  psramStep("lv_init", free0);
  lv_tick_set_cb(tick);
  disp_ = lv_display_create(W, H);
  if (!disp_) return false;
  lv_display_set_color_format(disp_, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(disp_, fb_, nullptr, FB_BYTES, LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(disp_, flush);
  lv_display_delete_refr_timer(disp_);  // refreshed by commit() and run() only
  lv_display_add_event_cb(
      disp_, [](lv_event_t *) { dirty_ = true; }, LV_EVENT_INVALIDATE_AREA, nullptr);
  psramStep("display", free0);

  indev_ = lv_indev_create();
  if (!indev_) return false;
  lv_indev_set_type(indev_, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev_, readPointer);
  lv_indev_set_mode(indev_, LV_INDEV_MODE_EVENT);  // read when the loop has a sample, no read timer
  lv_indev_set_display(indev_, disp_);

  lv_obj_t *scr = lv_display_get_screen_active(disp_);
  lv_obj_set_scrollable(scr, false);
  lv_obj_add_event_cb(scr, onScreenEvent, LV_EVENT_ALL, nullptr);
  native_ = lv_obj_create(scr);
  if (!native_) return false;
  lv_obj_remove_style_all(native_);
  lv_obj_set_clickable(native_, false);
  lv_obj_set_scrollable(native_, false);
  lv_obj_set_size(native_, W, H);
  psramStep("objects", free0);
  return true;
}

// Undoes a setupLvgl() that stopped part way: LVGL (with the display, input and objects it made) and the buffer.
void teardownLvgl()
{
  if (lv_is_initialized()) lv_deinit();
  disp_ = nullptr;
  indev_ = nullptr;
  native_ = nullptr;
  heap_caps_free(fb_);
  fb_ = nullptr;
}

// A queued /cmd touch, through the same input path as a finger. Times are synthetic, so a hold needs no waiting.
void play(const Injected &in, int64_t ms)
{
  int x = std::clamp<int>(in.x, 0, W - 1), y = std::clamp<int>(in.y, 0, H - 1);
  if (in.kind == Inject::Release) {
    feed(false, sample_.x, sample_.y, ms);
    return;
  }
  touchCancel();  // a touch still down (a press without its release) ends without a gesture
  switch (in.kind) {
    case Inject::Press:
      feed(true, x, y, ms);
      return;
    case Inject::Tap:
      feed(true, x, y, ms);
      feed(false, x, y, ms);
      return;
    case Inject::Hold:
      feed(true, x, y, ms);
      feed(true, x, y, ms + INJECT_HOLD_MS);
      feed(false, x, y, ms + INJECT_HOLD_MS);
      return;
    default:
      break;
  }
  int dx = in.kind == Inject::Left ? -INJECT_SWIPE_X : in.kind == Inject::Right ? INJECT_SWIPE_X : 0;
  int dy = in.kind == Inject::Up ? -INJECT_SWIPE_Y : in.kind == Inject::Down ? INJECT_SWIPE_Y : 0;
  // Start where the whole swipe stays on the screen.
  x = std::clamp(x, std::max(0, -dx), W - 1 - std::max(0, dx));
  y = std::clamp(y, std::max(0, -dy), H - 1 - std::max(0, dy));
  feed(true, x, y, ms);
  feed(true, x + dx, y + dy, ms);
  feed(false, x + dx, y + dy, ms);
}

}  // namespace

bool init(const Hooks &hooks)
{
  if (mode_ != Mode::Off) return mode_ == Mode::Ready;
  owner_ = xTaskGetCurrentTaskHandle();
  hooks_ = hooks;
  inject_q_ = xQueueCreate(8, sizeof(Injected));  // without LVGL too: injected touches work in Degraded
  if (setupLvgl()) {
    mode_ = Mode::Ready;
    return true;
  }
  teardownLvgl();
  mode_ = Mode::Degraded;
  ESP_LOGE(TAG, "LVGL could not start (out of memory): pictures go to the panel without it");
  return false;
}

bool ready() { return mode_ == Mode::Ready; }

HeapUse heapUse() { return { lv_psram_used(), lv_psram_peak(), lv_psram_blocks() }; }

bool isOwner() { return owner_ && xTaskGetCurrentTaskHandle() == owner_; }

void present(const uint16_t *landscape)
{
  ownerOnly("ui::present");
  if (!landscape || mode_ == Mode::Off) return;
  if (mode_ == Mode::Ready) {  // every page is a native screen: a picture has no place while LVGL runs
    static bool told = false;
    if (!told) ESP_LOGW(TAG, "present() while LVGL runs: ignored");
    told = true;
    return;
  }
  shown_.store(landscape, std::memory_order_release);
  panel_behind_ = true;
  pump(nowMs());
}

uint32_t run(int64_t now_ms, uint32_t frame_ms)
{
  ownerOnly("ui::run");
  if (mode_ == Mode::Off) return UINT32_MAX;
  pass_++;
  Injected in;
  while (inject_q_ && xQueueReceive(inject_q_, &in, 0) == pdTRUE) play(in, now_ms);

  if (!panel_active_.load(std::memory_order_acquire)) return UINT32_MAX;  // suspended: no timers, no refresh, no push
  uint32_t wait = mode_ == Mode::Ready ? lv_timer_handler() : LV_NO_TIMER_READY;
  if (wait == LV_NO_TIMER_READY || frame_ms) wait = UINT32_MAX;  // the frame's own wake runs the timers
  // an animation (or anything else) changed what is on screen; with frames, the next one's commit() draws it
  if (dirty_ && mode_ == Mode::Ready && !frame_ms) refresh();
  pump(now_ms);
  if (panel_behind_ && !hal::display::faulted() && panel_active_.load(std::memory_order_acquire)) {
    // a frame still owed to the panel: come back for it (next pass, or when the back-off ends)
    wait = std::min<uint32_t>(wait, retry_at_ms_ > now_ms ? (uint32_t)(retry_at_ms_ - now_ms) : 0);
  }
  return wait;
}

lv_obj_t *nativeLayer() { return mode_ == Mode::Ready ? native_ : nullptr; }

void commit()
{
  ownerOnly("ui::commit");
  if (mode_ == Mode::Ready && dirty_ && panel_active_.load(std::memory_order_acquire)) refresh();
}

void suspend() { panel_active_.store(false, std::memory_order_release); }

void resume()
{
  if (!panel_active_.load(std::memory_order_relaxed)) activations_.fetch_add(1, std::memory_order_release);
  panel_active_.store(true, std::memory_order_release);
}

bool faulted() { return hal::display::faulted(); }

const uint16_t *frame() { return shown_.load(std::memory_order_acquire); }

void touchSample(bool down, int x, int y, int64_t ms)
{
  ownerOnly("ui::touchSample");
  feed(down, x, y, ms);
}

void touchCancel()
{
  ownerOnly("ui::touchCancel");
  if (!pressed_) return;
  cancelling_ = true;
  feed(false, sample_.x, sample_.y, sample_.ms);
  cancelling_ = false;
}

bool touchInject(const char *kind, int x, int y)
{
  static const char *const NAMES[] = { "tap", "hold", "left", "right", "up", "down", "press", "release" };
  for (size_t i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); i++) {
    if (strcmp(kind, NAMES[i]) == 0) {
      Injected in = { (Inject)i, (int16_t)std::clamp(x, -1, W), (int16_t)std::clamp(y, -1, H) };
      return inject_q_ && xQueueSend(inject_q_, &in, 0) == pdTRUE;
    }
  }
  return false;
}

namespace {
bool touching_ = false;
bool swallow_touch_ = false;  // this touch woke the screen (or the board): its release is no gesture
int64_t last_poll_ms_ = 0;
}  // namespace

TouchPoll pollTouch(int64_t now_ms, bool screen_on)
{
  TouchPoll p;
  if (now_ms - last_poll_ms_ < TOUCH_POLL_MS) return p;
  last_poll_ms_ = now_ms;
  int x = 0, y = 0;
  p.down = hal::touch::wanted(touching_) && hal::touch::read(x, y);
  if (!screen_on) {
    p.wake = p.down && !touching_;  // a touch wakes the dark screen, and does nothing else
    touching_ = p.down;
    swallow_touch_ = true;  // the release must not turn into a gesture
    touchCancel();
  } else if (swallow_touch_) {
    touching_ = p.down;
    if (!p.down) swallow_touch_ = false;
    touchCancel();
  } else {
    touching_ = p.down;
    touchSample(p.down, x, y, now_ms);  // through LVGL's input to the screen: the down, move and up hooks
  }
  return p;
}

bool touching() { return touching_; }

void touchWoke()
{
  touching_ = true;
  swallow_touch_ = true;
}

uint32_t touchWaitMs(int64_t now_ms, uint32_t wait)
{
  if (hal::touch::active(touching_)) {
    int64_t since = now_ms - last_poll_ms_;
    wait = std::min(wait, since >= TOUCH_POLL_MS ? 0u : (uint32_t)(TOUCH_POLL_MS - since));
  }
  return wait;
}

}  // namespace ui
