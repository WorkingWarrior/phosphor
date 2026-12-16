#include "runtime.h"

#include <algorithm>
#include <climits>
#include <cstring>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "../../hal/display.h"
#include "lvgl.h"

namespace ui {

namespace {

constexpr const char *TAG = "ui";
constexpr size_t FB_BYTES = (size_t)W * H * sizeof(uint16_t);
constexpr int RETRIES_BEFORE_BACKOFF = 3;  // a frame that did not reach the panel: re-sent on the next passes
constexpr int64_t RETRY_BACKOFF_MS = 1000;  // then no more often than this
// Synthetic gestures (/cmd touch): far enough past the classifier's thresholds (ui/runtime/gesture.h).
constexpr int INJECT_SWIPE_X = 60, INJECT_SWIPE_Y = 40;
constexpr int64_t INJECT_HOLD_MS = 700;

Hooks hooks_ = {};
lv_display_t *disp_ = nullptr;
lv_indev_t *indev_ = nullptr;
lv_obj_t *image_ = nullptr;
lv_image_dsc_t picture_ = {};
uint16_t *fb_ = nullptr;
bool frame_ready_ = false;  // the frame buffer holds a completed frame

bool repush_ = false;  // the last completed frame did not reach the panel whole
int push_fails_ = 0;
int64_t retry_at_ms_ = 0;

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

void send(const uint16_t *frame)
{
  int64_t t0 = esp_timer_get_time();
  hal::display::PushResult r = hal::display::push_frame(frame);
  bool ok = r == hal::display::PushResult::Ok;
  if (hooks_.pushed) hooks_.pushed((uint32_t)(esp_timer_get_time() - t0), ok);
  if (ok) {
    repush_ = false;
    push_fails_ = 0;
    return;
  }
  if (r == hal::display::PushResult::Faulted) {
    ESP_LOGE(TAG, "display faulted");
    repush_ = false;
    return;
  }
  repush_ = true;
  push_fails_++;
  retry_at_ms_ = push_fails_ >= RETRIES_BEFORE_BACKOFF ? nowMs() + RETRY_BACKOFF_MS : 0;
  ESP_LOGW(TAG, "frame did not reach the panel (%d)", push_fails_);
}

// DIRECT mode: LVGL draws the invalid areas in place in the one frame buffer. Only when the last area of a refresh is
// done is the frame complete; then it goes to the panel whole. flush_ready always, or LVGL would wait for good.
void flush(lv_display_t *disp, const lv_area_t *, uint8_t *)
{
  if (lv_display_flush_is_last(disp)) {
    frame_ready_ = true;
    if (!hal::display::faulted()) send(fb_);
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

// The bridge screen's touch events, back to the board's touch handling. CLICKED is not used: the board's gesture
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
  if (!indev_ || (!down && !pressed_)) return;  // nothing new while released
  sample_ = { down, x, y, ms };
  lv_indev_read(indev_);
  pressed_ = down;
}

void refresh()
{
  if (!disp_ || hal::display::faulted()) return;
  lv_display_refr_timer(nullptr);  // the refresh timer is deleted: refresh the default (only) display now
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
  hooks_ = hooks;
  inject_q_ = xQueueCreate(8, sizeof(Injected));
  fb_ = (uint16_t *)heap_caps_aligned_calloc(64, 1, FB_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!inject_q_ || !fb_) return false;

  lv_init();
  lv_tick_set_cb(tick);
  disp_ = lv_display_create(W, H);
  if (!disp_) return false;
  lv_display_set_color_format(disp_, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(disp_, fb_, nullptr, FB_BYTES, LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(disp_, flush);
  lv_display_delete_refr_timer(disp_);  // refreshed by present() only

  indev_ = lv_indev_create();
  if (!indev_) return false;
  lv_indev_set_type(indev_, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev_, readPointer);
  lv_indev_set_mode(indev_, LV_INDEV_MODE_EVENT);  // read when the loop has a sample, no read timer
  lv_indev_set_display(indev_, disp_);

  lv_obj_t *scr = lv_display_get_screen_active(disp_);
  lv_obj_set_scrollable(scr, false);
  lv_obj_add_event_cb(scr, onScreenEvent, LV_EVENT_ALL, nullptr);
  image_ = lv_image_create(scr);
  if (!image_) return false;
  lv_obj_set_clickable(image_, false);  // presses land on the screen
  lv_obj_set_pos(image_, 0, 0);
  picture_.header.magic = LV_IMAGE_HEADER_MAGIC;
  picture_.header.cf = LV_COLOR_FORMAT_RGB565;
  picture_.header.w = W;
  picture_.header.h = H;
  picture_.header.stride = W * sizeof(uint16_t);
  picture_.data_size = FB_BYTES;
  return true;
}

void present(const uint16_t *landscape)
{
  if (!image_ || !landscape) return;
  picture_.data = (const uint8_t *)landscape;
  // Same descriptor, new pixels: correct only while LVGL caches no images (CONFIG_LV_CACHE_DEF_SIZE=0 and
  // CONFIG_LV_IMAGE_HEADER_CACHE_DEF_CNT=0, the defaults); lv_image_cache_drop is not public API in 9.6.
  lv_image_set_src(image_, &picture_);
  lv_obj_invalidate(image_);
  refresh();
}

uint32_t run(int64_t now_ms)
{
  if (!disp_) return UINT32_MAX;
  Injected in;
  while (xQueueReceive(inject_q_, &in, 0) == pdTRUE) play(in, now_ms);

  uint32_t wait = lv_timer_handler();
  if (repush_ && !hal::display::faulted()) {
    if (now_ms >= retry_at_ms_) {
      send(fb_);  // at most one retry per pass
    }
    if (repush_) wait = std::min<uint32_t>(wait, retry_at_ms_ > now_ms ? (uint32_t)(retry_at_ms_ - now_ms) : 0);
  }
  return wait == LV_NO_TIMER_READY ? UINT32_MAX : wait;
}

bool faulted() { return hal::display::faulted(); }

const uint16_t *frame() { return frame_ready_ ? fb_ : nullptr; }

void touchSample(bool down, int x, int y, int64_t ms) { feed(down, x, y, ms); }

void touchCancel()
{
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

}  // namespace ui
