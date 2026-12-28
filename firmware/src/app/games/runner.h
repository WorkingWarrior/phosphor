#pragma once

// The endless runner as a game (batch 3d): the title, the run and the game-over screen around the world in
// runner_sim.h, the best score, the zone banner timer and the sounds. Pure logic: time and the random seed come from the
// caller, so firmware/test/runner_host_test.cpp runs the code the device runs. Drawing is elsewhere.

#include <cstdint>

#include "runner_sim.h"

namespace app::games {

class Runner {
 public:
  using Seed = uint32_t (*)();
  explicit Runner(Seed seed) : seed_(seed) {}

  enum class Phase : uint8_t { Ready, Run, Dead };
  enum class Input : uint8_t { Tap, Hold, SwipeVertical, Other };
  struct Tone {
    uint16_t hz = 0, ms = 0;
  };

  static constexpr int64_t RETRY_AFTER_MS = 600;  // the game-over screen takes no tap before this
  static constexpr int64_t ZONE_BANNER_MS = 2200; // the new zone's name shows this long
  static constexpr float MAX_DT_S = 0.1f;         // a longer gap between ticks is played as this (the world pauses)
  static constexpr float STEP_S = 0.008f;         // small steps keep the jump arc and the collision test honest
  static constexpr float FALL_CELLS_S = 70.0f;    // a runner that fell into a pit sinks this fast
  static constexpr float FALL_TO = -20.0f;

  // The stored best score; view: world cells across the screen (theme dependent).
  void enter(uint32_t hi, float view, int64_t now);
  // Finger edges from the touch driver: in a run the upper half jumps and the lower half ducks at once.
  void touch(bool down, int y, int screen_h);
  bool touchDown() const { return ph_ == Phase::Run; }  // a touch in a run is used up at touch-down
  bool swipesLocked() const { return ph_ == Phase::Run; }
  bool gesture(Input in, int64_t now);
  // Steps the world; true while what is shown moves.
  bool tick(int64_t now, float view);
  bool takeTone(Tone &t);

  Phase phase() const { return ph_; }
  const runner::Sim &sim() const { return sim_; }
  uint32_t score() const { return (uint32_t)sim_.score(); }
  uint32_t hi() const { return hi_; }
  bool newHi() const { return new_hi_; }
  bool retryOpen(int64_t now) const { return ph_ == Phase::Dead && now - dead_ms_ > RETRY_AFTER_MS; }
  bool zoneBanner(int64_t now) const { return ph_ == Phase::Run && zone_until_ - now > 0; }

 private:
  void start(int64_t now);
  void die(int64_t now);
  void beep(uint16_t hz, uint16_t ms);

  Seed seed_;
  runner::Sim sim_;
  Phase ph_ = Phase::Ready;
  uint32_t hi_ = 0;
  bool new_hi_ = false;
  int64_t last_ms_ = 0, dead_ms_ = 0, zone_until_ = 0;
  Tone out_[2];
  int out_n_ = 0;
};

}  // namespace app::games
