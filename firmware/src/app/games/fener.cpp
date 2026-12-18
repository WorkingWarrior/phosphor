#include "fener.h"

#include <algorithm>

namespace app::games {

namespace {
using Tone = Fener::Tone;
constexpr Tone SND_SAVE[] = { { 2000, 40 } };
constexpr Tone SND_CRASH[] = { { 800, 90 }, { 500, 90 }, { 300, 90 } };
constexpr Tone SND_BONUS[] = { { 1000, 70 }, { 1500, 70 }, { 2000, 90 } };
constexpr Tone SND_OVER[] = { { 400, 600 } };
constexpr Tone SND_HI[] = { { 400, 600 }, { 0, 100 }, { 2400, 70 }, { 0, 20 }, { 2400, 70 }, { 0, 20 }, { 2400, 70 } };
template <int N> constexpr int count(const Tone (&)[N]) { return N; }
}  // namespace

// Sound: the speaker plays one tone at a time, so melodies are a small queue stepped from tick().
void Fener::beep(uint16_t hz, uint16_t ms, uint8_t n, uint16_t gap)
{
  if (out_n_ < 4) out_[out_n_++] = { hz, ms, n, gap };
}

bool Fener::takeTone(Tone &t)
{
  if (!out_n_) return false;
  t = out_[0];
  for (int i = 1; i < out_n_; i++) out_[i - 1] = out_[i];
  out_n_--;
  return true;
}

void Fener::playSeq(const Tone *n, int c)
{
  c = std::min(c, 8);
  for (int i = 0; i < c; i++) sq_[i] = n[i];
  sq_n_ = c;
  sq_i_ = 0;
  sq_next_ = 0;
}

void Fener::soundTick(int64_t now)
{
  if (sq_i_ >= sq_n_ || now - sq_next_ < 0) return;
  const Tone &n = sq_[sq_i_++];
  if (n.hz) beep(n.hz, n.ms);
  sq_next_ = now + n.ms + 15;
}

float Fener::tickMs() const
{
  const Pace &m = MODES[game_];
  int v = score_ % WRAP, h = v / 100, w = v % 100;
  if (score_ >= WRAP) h = std::max(h, MIN_HUNDRED_AFTER_WRAP);
  return std::max(m.t_min, m.t0 - m.per_h * h - m.per_w * w);
}

void Fener::enter(uint16_t hi_a, uint16_t hi_b, bool click)
{
  hi_[0] = hi_a;
  hi_[1] = hi_b;
  click_ = click;
  ph_ = Phase::Title;
  sq_n_ = sq_i_ = 0;
  sq_next_ = 0;
  out_n_ = 0;
  changed_ = true;
}

void Fener::exit()
{
  ph_ = Phase::Title;
  out_n_ = 0;
}

void Fener::start(int g, int64_t now)
{
  game_ = g & 1;
  score_ = miss_ = bonus_left_ = 0;
  keeper_ = 1;
  nships_ = 0;
  std::fill(turned_, turned_ + LANES, false);
  std::fill(wreck_, wreck_ + LANES, false);
  wave_phase_ = 0;
  last_spawn_lane_ = -1;
  new_hi_ = false;
  ph_ = Phase::Ready;
  ph_t0_ = now;
  last_input_ = now;
  beep(1760, 50, 2, 90);
  sq_n_ = sq_i_ = 0;
  sq_next_ = now + 260;
  changed_ = true;
}

void Fener::endGame(int64_t now)
{
  ph_ = Phase::Over;
  ph_t0_ = now;
  new_hi_ = score_ > hi_[game_];
  if (new_hi_) {
    hi_[game_] = (uint16_t)std::min(score_, 65535);
    playSeq(SND_HI, count(SND_HI));
  } else {
    playSeq(SND_OVER, count(SND_OVER));
  }
  changed_ = true;
}

// One tick. Same order as design/fener-bekcisi-mc.py: everybody one step left, the ship that reaches the rocks is
// settled, then at most one new ship is born.
void Fener::step(int64_t now)
{
  std::fill(turned_, turned_ + LANES, false);
  std::fill(wreck_, wreck_ + LANES, false);
  for (int i = 0; i < nships_; i++) ships_[i].pos--;
  bool crashed = false, over = false, sound = false;
  for (int i = nships_ - 1; i >= 0; i--) {
    if (ships_[i].pos != 0) continue;
    int lane = ships_[i].lane;
    ships_[i] = ships_[--nships_];
    sound = true;
    if (lane == keeper_) {
      int pts = bonus_left_ > 0 ? 2 : 1;
      if (bonus_left_ > 0) bonus_left_--;
      int before = score_ % WRAP;
      score_ += pts;
      turned_[lane] = true;
      playSeq(SND_SAVE, count(SND_SAVE));
      for (int b = 0; b < 2; b++) {
        if (before < BONUS_AT[b] && score_ % WRAP >= BONUS_AT[b]) {
          if (miss_ > 0) miss_ = 0;
          else bonus_left_ = BONUS_SAVES;
          playSeq(SND_BONUS, count(SND_BONUS));
        }
      }
    } else {
      wreck_[lane] = true;
      miss_++;
      crashed = true;
      playSeq(SND_CRASH, count(SND_CRASH));
      if (miss_ >= MAX_MISS) over = true;
    }
  }
  wave_phase_ ^= 1;
  if (over) {
    endGame(now);
    return;
  }

  // spawn: one per tick; the lane needs P5 and P4 free; right after a spawn and at a fast tick only the same lane
  const Pace &m = MODES[game_];
  int v = score_ % WRAP;
  int nmax = v >= FAST_SHIPS_FROM ? m.max_hi : m.max_lo;
  float p = m.p0 + m.per_h_p * (v / 100);
  float T = tickMs();
  bool spawned = false;
  if (nships_ < nmax && rnd() < p) {
    int free_lane[LANES], nf = 0;
    for (int l = 0; l < LANES; l++) {
      bool busy = false;
      for (int i = 0; i < nships_; i++) busy |= ships_[i].lane == l && ships_[i].pos >= GAP_POS;
      if (!busy && !(last_spawn_lane_ >= 0 && T < FAST_TICK_MS && l != last_spawn_lane_)) free_lane[nf++] = l;
    }
    if (nf) {
      int l = free_lane[rng_() % nf];
      ships_[nships_++] = { (int8_t)l, (int8_t)SPAWN_POS };
      last_spawn_lane_ = (int8_t)l;
      spawned = true;
    }
  }
  if (!spawned) last_spawn_lane_ = -1;

  if (crashed) {
    ph_ = Phase::Crash;
    crash_until_ = now + CRASH_FREEZE_MS;
  } else {
    next_tick_ = now + (int64_t)T;
    if (click_ && !sound && !soundBusy(now)) beep(1000, 6);
  }
  changed_ = true;
}

void Fener::pause(int64_t now)
{
  if (ph_ != Phase::Run) return;
  int64_t rem = next_tick_ - now;
  pause_rem_ = rem > 0 ? rem : 0;
  ph_ = Phase::Pause;
  changed_ = true;
}

void Fener::resume(int64_t now)
{
  ph_ = Phase::Run;
  next_tick_ = now + std::max(pause_rem_, RESUME_DELAY_MS);
  last_input_ = now;
  changed_ = true;
}

void Fener::moveKeeper(int y, int64_t now)
{
  int l = y < LANE_SPLIT_Y[0] ? 0 : y < LANE_SPLIT_Y[1] ? 1 : 2;
  last_input_ = now;
  if (l != keeper_) {
    keeper_ = l;
    changed_ = true;
  }
}

bool Fener::touchDown(int y, int64_t now)
{
  if (!playing()) return false;
  if (ph_ != Phase::Over) moveKeeper(y, now);
  return true;
}

bool Fener::gesture(Input in, int x, int y, int64_t now)
{
  last_input_ = now;
  if (playing()) {  // a release that was not taken at touch-down (the /cmd touch test path), a hold, or a swipe
    if (in == Input::Tap && ph_ != Phase::Over) moveKeeper(y, now);
    if (in == Input::Hold && ph_ == Phase::Run) pause(now);
    return true;
  }
  if (ph_ == Phase::Pause) {
    if (in == Input::Tap) resume(now);
    return in == Input::Tap || in == Input::Hold;
  }
  // the title
  if (in == Input::Tap) {
    if (y < CLICK_Y && x >= CLICK_X) {
      click_ = !click_;
      beep(click_ ? 1046 : 523, 40);
      changed_ = true;
    } else {
      start(x < TITLE_SPLIT_X ? 0 : 1, now);
    }
    return true;
  }
  return in == Input::Hold;
}

bool Fener::tick(int64_t now)
{
  soundTick(now);
  switch (ph_) {
    case Phase::Ready:
      if (now - ph_t0_ >= READY_MS) {
        ph_ = Phase::Run;
        next_tick_ = now + (int64_t)tickMs();
        last_input_ = now;
        changed_ = true;
      }
      break;
    case Phase::Run:
      if (now - last_input_ >= AUTO_PAUSE_MS) pause(now);
      else if (now - next_tick_ >= 0) step(now);
      break;
    case Phase::Crash:
      if (now - crash_until_ >= 0) {
        std::fill(wreck_, wreck_ + LANES, false);
        ph_ = Phase::Run;
        next_tick_ = now + (int64_t)tickMs();
        last_input_ = now;
        changed_ = true;
      }
      break;
    case Phase::Over:
      if (now - ph_t0_ >= OVER_TOTAL_MS) {
        ph_ = Phase::Title;
        changed_ = true;
      }
      break;
    default: break;
  }
  bool c = changed_;
  changed_ = false;
  return c;
}

}  // namespace app::games
