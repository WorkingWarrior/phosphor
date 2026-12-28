#include "tools.h"

#include <algorithm>
#include <cmath>

namespace app {

Tilt tiltFromGravity(float gx, float gy, float gz)
{
  float m = std::sqrt(gx * gx + gy * gy + gz * gz);
  if (m < 0.3f) m = 1;
  gx /= m, gy /= m, gz /= m;
  Tilt t;
  t.flat = std::fabs(gz) > 0.7f;
  t.ax = std::asin(std::clamp(gx, -1.0f, 1.0f)) * 57.2958f;
  t.ay = std::asin(std::clamp(t.flat ? gy : gz, -1.0f, 1.0f)) * 57.2958f;
  return t;
}

void Level::load(float zero_x, float zero_y)
{
  zero_x_ = zero_x;
  zero_y_ = zero_y;
}

void Level::setZero(const Tilt &raw, int64_t now)
{
  zero_x_ = raw.ax;  // the zero is kept as the raw angle
  zero_y_ = raw.ay;
  note_clear_ = false;
  note_until_ = now + NOTE_MS;
}

void Level::clearZero(int64_t now)
{
  zero_x_ = zero_y_ = 0;
  note_clear_ = true;
  note_until_ = now + NOTE_MS;
}

bool Level::isLevel(const Tilt &t) { return std::fabs(t.ax) < LEVEL_DEG && std::fabs(t.ay) < LEVEL_DEG; }

void Coin::enter(int64_t now)
{
  flipping_ = false;
  cool_ = now + ENTER_COOL_MS;
}

bool Coin::flip(int64_t now, bool tails)
{
  if (flipping_) return false;
  flipping_ = true;
  start_ = now;
  result_ = tails ? 1 : 0;
  return true;
}

bool Coin::tick(int64_t now, float shake, bool tails)
{
  if (flipping_ && now - start_ >= FLIP_MS) {
    flipping_ = false;
    last_face_ = result_;
    count_[result_]++;
    cool_ = now + LAND_COOL_MS;
    return true;
  }
  if (!flipping_ && now > cool_ && shake > SHAKE) flip(now, tails);
  return false;
}

void Coin::reset()
{
  count_[0] = count_[1] = 0;
  last_face_ = -1;
}

Coin::Pose Coin::pose(int64_t now) const
{
  Pose p;
  p.face = last_face_ < 0 ? 0 : last_face_;
  if (!flipping_) return p;
  float t = std::clamp((float)(now - start_) / FLIP_MS, 0.0f, 1.0f);
  float e = 1.0f - (1.0f - t) * (1.0f - t);
  float turns = 6 + result_;  // half turns: even ends heads up, odd tails
  p.c = std::cos(3.14159265f * turns * e);
  p.face = p.c >= 0 ? 0 : 1;
  p.hop = std::sin(3.14159265f * t) * 30.0f;
  return p;
}

void Breathe::enter()
{
  running_ = false;
  phase_ = cycles_ = 0;
  elapsed_ = 0;
}

bool Breathe::toggle(int64_t now)
{
  running_ = !running_;
  last_ = now;
  return running_;
}

bool Breathe::tick(int64_t now)
{
  if (!running_) return false;
  elapsed_ += (uint32_t)(now - last_);
  last_ = now;
  if (elapsed_ < PHASE_MS) return false;
  elapsed_ -= PHASE_MS;
  phase_ = (phase_ + 1) % 4;
  if (phase_ == 0) cycles_++;
  return true;
}

int Breathe::size(int small, int big) const
{
  float t = std::clamp((float)elapsed_ / PHASE_MS, 0.0f, 1.0f);
  float e = t * t * (3 - 2 * t);
  switch (phase_) {
    case 0: return small + (int)((big - small) * e);
    case 1: return big;
    case 2: return big - (int)((big - small) * e);
    default: return small;
  }
}

int Breathe::toneHz(int phase)
{
  static const int HZ[4] = { 523, 440, 392, 440 };
  return HZ[phase & 3];
}

Score::Tap Score::tap(int side, bool reset_key, int64_t now)
{
  if (reset_key) {
    if (armed(now)) {  // the second tap within ARM_MS
      points_[0] = points_[1] = 0;
      armed_until_ = 0;
      return Tap::Reset;
    }
    armed_until_ = now + ARM_MS;
    return Tap::Armed;
  }
  uint8_t &p = points_[side & 1];
  if (p < 99) p++;
  return Tap::Point;
}

void Score::hold(int side, bool reset_key)
{
  if (reset_key) return;
  uint8_t &p = points_[side & 1];
  if (p > 0) p--;
}

bool Score::tick(int64_t now)
{
  if (!armed_until_ || now < armed_until_) return false;
  armed_until_ = 0;
  return true;
}

const Lamp::Color Lamp::COLORS[] = {
  { 255, 190, 110 }, { 205, 225, 255 }, { 255, 130, 0 }, { 255, 0, 0 }, { 0, 230, 40 }, { 20, 60, 255 }, { 0, 0, 0 },
};
const int Lamp::COUNT = sizeof(COLORS) / sizeof(COLORS[0]);

void Lamp::tap(int64_t now)
{
  idx_ = (idx_ + 1) % COUNT;
  name_until_ = now + NAME_MS;
}

bool Lamp::tick(int64_t now)
{
  if (!name_until_ || now < name_until_) return false;
  name_until_ = 0;
  return true;
}

uint32_t Lamp::rgb(int64_t now) const
{
  if (!rainbow()) return (uint32_t)COLORS[idx_].r << 16 | COLORS[idx_].g << 8 | COLORS[idx_].b;
  int h = (int)(now / 45 % 360);  // hue at full saturation and value
  int s = h / 60, f = (h % 60) * 255 / 60, up = f, down = 255 - f;
  int r, g, b;
  switch (s) {
    case 0: r = 255, g = up, b = 0; break;
    case 1: r = down, g = 255, b = 0; break;
    case 2: r = 0, g = 255, b = up; break;
    case 3: r = 0, g = down, b = 255; break;
    case 4: r = up, g = 0, b = 255; break;
    default: r = 255, g = 0, b = down; break;
  }
  return (uint32_t)r << 16 | g << 8 | b;
}

bool Lamp::darkInk() const
{
  if (rainbow()) return true;
  const Color &c = COLORS[idx_];
  return (c.r * 3 + c.g * 6 + c.b) / 10 > 110;
}

int Lamp::brighter(int pct) { return std::min(100, (pct / 10 + 1) * 10); }
int Lamp::dimmer(int pct) { return std::max(5, (pct + 9) / 10 * 10 - 10); }

}  // namespace app
