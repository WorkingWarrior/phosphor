#include "runner.h"

namespace app::games {

void Runner::beep(uint16_t hz, uint16_t ms)
{
  if (out_n_ < 2) out_[out_n_++] = { hz, ms };
}

bool Runner::takeTone(Tone &t)
{
  if (!out_n_) return false;
  t = out_[0];
  out_[0] = out_[1];
  out_n_--;
  return true;
}

void Runner::enter(uint32_t hi, float view, int64_t now)
{
  hi_ = hi;
  sim_.reset(seed_(), view);
  ph_ = Phase::Ready;
  new_hi_ = false;
  last_ms_ = now;
  out_n_ = 0;
}

void Runner::start(int64_t now)
{
  sim_.reset(seed_(), sim_.view);
  new_hi_ = false;
  ph_ = Phase::Run;
  last_ms_ = now;
  zone_until_ = 0;
}

void Runner::die(int64_t now)
{
  ph_ = Phase::Dead;
  dead_ms_ = now;
  if (score() > hi_) {
    hi_ = score();
    new_hi_ = true;
  }
  beep(150, 220);
}

void Runner::touch(bool down, int y, int screen_h)
{
  if (ph_ != Phase::Run) return;
  if (!down) sim_.release();
  else if (y < screen_h / 2) sim_.touchTop();
  else sim_.touchBottom();
}

bool Runner::gesture(Input in, int64_t now)
{
  if (in == Input::Tap && (ph_ == Phase::Ready || retryOpen(now))) {
    start(now);
    return true;
  }
  // taps and up/down swipes (a sloppy tap) were already used as the touch edge; they must not reach the volume control
  return in == Input::Tap || in == Input::Hold || in == Input::SwipeVertical;
}

bool Runner::tick(int64_t now, float view)
{
  float dt = (float)(now - last_ms_) / 1000.0f;
  last_ms_ = now;
  if (dt > MAX_DT_S) dt = MAX_DT_S;
  if (ph_ == Phase::Run) {
    sim_.view = view;
    float left = dt;
    while (left > 0 && !sim_.dead) {
      float h = runner::rmin(left, STEP_S);
      sim_.step(h);
      left -= h;
    }
    uint32_t ev = sim_.ev;
    sim_.ev = 0;
    if (ev & runner::EV_ZONE) zone_until_ = now + ZONE_BANNER_MS;
    if (sim_.dead) die(now);
    else if (ev & runner::EV_ARROW) beep(1500, 10);
    else if (ev & runner::EV_MILE) beep(1318, 22);
    else if (ev & runner::EV_JUMP) beep(740, 18);
    else if (ev & runner::EV_DUCK) beep(420, 14);
    return true;
  }
  if (ph_ == Phase::Dead && sim_.fell && sim_.y > FALL_TO) {
    sim_.y -= FALL_CELLS_S * dt;  // it falls into the pit
    return true;
  }
  return false;
}

}  // namespace app::games
