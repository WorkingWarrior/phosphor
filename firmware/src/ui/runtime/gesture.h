#pragma once

// Touch gestures of the bar as a pure state machine: one finger, landscape screen pixels, milliseconds. No ESP-IDF, no
// LVGL, so the product's thresholds are pinned by a host test (test/gesture_host_test.cpp).
//
// The rules (unchanged from Touch349Board::trackGesture, where they lived until GUI refactor stage 0):
//   - touch-down: the caller may let an open app act on it at once (a game jumps on press); if it does, the touch is
//     used up and its release is no gesture;
//   - hold: fires once while the finger is still down, after LONG_PRESS_MS, if it moved less than HOLD_MAX_MOVE_PX in
//     total (|dx| + |dy| from the touch-down point); the release after a hold is no gesture either;
//   - release: a horizontal swipe needs |dx| >= SWIPE_MIN_PX and |dx| > |dy| * 6 / 5 (integer arithmetic); else a
//     vertical swipe needs |dy| >= VSWIPE_MIN_PX and |dy| > |dx|; anything else is a tap at the touch-down point.
// Exactly one of tap, hold or swipe comes out of one touch, or none when the app used it: a swipe is never also a tap.

#include <cstdint>
#include <cstdlib>

namespace gesture {

constexpr int SWIPE_MIN_PX = 50;
constexpr int VSWIPE_MIN_PX = 34;
constexpr int LONG_PRESS_MS = 700;
constexpr int HOLD_MAX_MOVE_PX = 20;  // exclusive: a hold needs |dx| + |dy| < this

enum class Kind : uint8_t { None, Tap, LongPress, SwipeLeft, SwipeRight, SwipeUp, SwipeDown };

// What a release with this displacement from the touch-down point means (no hold fired, not used at touch-down).
inline Kind classifyRelease(int dx, int dy)
{
  int ax = std::abs(dx), ay = std::abs(dy);
  if (ax >= SWIPE_MIN_PX && ax > ay * 6 / 5) return dx < 0 ? Kind::SwipeLeft : Kind::SwipeRight;
  if (ay >= VSWIPE_MIN_PX && ay > ax) return dy < 0 ? Kind::SwipeUp : Kind::SwipeDown;
  return Kind::Tap;
}

// One touch from down to up. The caller feeds every reading; the results say what to deliver.
class Tracker {
 public:
  bool active() const { return active_; }
  int x0() const { return x0_; }
  int y0() const { return y0_; }
  int x() const { return x_; }
  int y() const { return y_; }

  // A finger came down. `used`: an open app acted on the touch-down (the release is then no gesture).
  void down(int x, int y, int64_t now_ms)
  {
    active_ = true;
    x0_ = x_ = x;
    y0_ = y_ = y;
    down_ms_ = now_ms;
    long_sent_ = false;
    used_ = false;
  }
  void markUsed() { used_ = true; }

  // The finger is still down at (x, y). True exactly once per touch: the hold fires now (at x0, y0).
  bool move(int x, int y, int64_t now_ms)
  {
    if (!active_) return false;
    x_ = x;
    y_ = y;
    int moved = std::abs(x - x0_) + std::abs(y - y0_);
    if (!long_sent_ && moved < HOLD_MAX_MOVE_PX && now_ms - down_ms_ >= LONG_PRESS_MS) {
      long_sent_ = true;
      return true;
    }
    return false;
  }

  // The finger left (last position from the last down/move). Kind::None when the hold already fired or the app used
  // the touch-down; else the release gesture, located at the touch-down point.
  Kind up()
  {
    if (!active_) return Kind::None;
    active_ = false;
    if (long_sent_ || used_) return Kind::None;
    return classifyRelease(x_ - x0_, y_ - y0_);
  }

 private:
  bool active_ = false;
  bool long_sent_ = false;
  bool used_ = false;
  int x0_ = 0, y0_ = 0, x_ = 0, y_ = 0;
  int64_t down_ms_ = 0;
};

}  // namespace gesture
