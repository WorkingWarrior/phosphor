#pragma once

// Fener Bekcisi (Lighthouse Keeper): the rules only. A Game & Watch style game: ships walk one position left per tick
// along three lanes; the keeper lights the lane a ship is about to reach the rocks in. A ship that arrives in the lit
// lane is saved (a point, two during the bonus), one in a dark lane is wrecked (a miss); three misses end the game. The
// fairness rules and every number are in design/fener-bekcisi.md and were measured with design/fener-bekcisi-mc.py;
// step() keeps the order of that script on purpose. Original art and names; from Nintendo's games only the genre rules.
// No clock, sound, NVS or drawing: the caller passes the time (ms, monotonic) and the random source, stores hi(game)
// and click() when they change, and plays the tones takeTone() hands out. Runs in the UI task.

#include <cstdint>

namespace app::games {

class Fener {
 public:
  struct Pace {
    float t0;       // tick (ms) at score 0
    float per_h;    // ms less per hundred points
    float per_w;    // ms less per point inside the hundred
    float t_min;    // fastest tick
    float p0;       // spawn chance per tick at score 0
    float per_h_p;  // more chance per hundred points
    uint8_t max_lo, max_hi;  // ships on screen below / from 500 points
  };
  static constexpr Pace MODES[2] = {
    { 650, 30, 0.9f, 320, 0.38f, 0.02f, 3, 4 },  // Game A
    { 520, 25, 0.7f, 260, 0.48f, 0.02f, 4, 5 },  // Game B
  };
  static constexpr int LANES = 3;
  static constexpr int POSITIONS = 5;              // P5 (spawn, right) .. P1 (danger, in front of the rocks)
  static constexpr int SPAWN_POS = POSITIONS + 1;  // a ship is born one tick before it shows at P5 (as in the script)
  static constexpr int GAP_POS = POSITIONS - 1;    // a lane takes a new ship only when P4 and P5 (and birth) are empty
  static constexpr int FAST_TICK_MS = 400;         // below this tick a second ship may only follow in the same lane
  static constexpr int MAX_MISS = 3;
  static constexpr int MAX_SHIPS = 8;
  static constexpr int WRAP = 1000;                  // the score shows 3 digits and rolls over
  static constexpr int MIN_HUNDRED_AFTER_WRAP = 5;   // after 999 the speed keeps at least the 500 level
  static constexpr int BONUS_AT[2] = { 300, 700 };   // misses are cleared here
  static constexpr int BONUS_SAVES = 20;             // double points for this many saves when there was nothing to clear
  static constexpr int FAST_SHIPS_FROM = 500;        // the second ship limit starts here
  static constexpr int64_t READY_MS = 1400;          // 2 beeps, then go
  static constexpr int64_t CRASH_FREEZE_MS = 1200;
  static constexpr int64_t OVER_BLINK_MS = 1200;     // all segments blink 3 times
  static constexpr int64_t OVER_TOTAL_MS = 2600;     // then the title screen
  static constexpr int64_t AUTO_PAUSE_MS = 30000;
  static constexpr int64_t RESUME_DELAY_MS = 700;    // first tick after a pause comes at least this late
  static constexpr int LANE_SPLIT_Y[2] = { 69, 117 };  // y below which a touch belongs to lane 0 / lane 1, else lane 2
  static constexpr int TITLE_SPLIT_X = 640 / 2 + 56;   // on the title, a tap left of this starts Game A
  static constexpr int CLICK_X = 480, CLICK_Y = 30;    // the click-sound switch: a title tap right of / above these

  enum class Phase : uint8_t { Title, Ready, Run, Crash, Over, Pause };
  enum class Input : uint8_t { Tap, Hold, Other };  // Other: a swipe
  struct Ship {
    int8_t lane, pos;  // pos 1..5 shown at P1..P5, SPAWN_POS not yet shown
  };
  struct Tone {
    uint16_t hz = 0, ms = 0;
    uint8_t count = 1;  // repeated count times, gap ms apart
    uint16_t gap = 0;
  };
  using Rng = uint32_t (*)();

  explicit Fener(Rng rng) : rng_(rng) {}

  void enter(uint16_t hi_a, uint16_t hi_b, bool click);  // the stored hi-scores and click setting; shows the title
  void exit();
  // A finger touched down: in play the lane changes right now. True when the game took it.
  bool touchDown(int y, int64_t now);
  // A finished gesture at (x, y). True when the game took it.
  bool gesture(Input in, int x, int y, int64_t now);
  // Steps the game; true when something visible changed.
  bool tick(int64_t now);
  bool takeTone(Tone &t);
  bool swipesLocked() const { return playing(); }

  // The time between ticks now (ms).
  float tickMs() const;

  Phase phase() const { return ph_; }
  int64_t phaseMs() const { return ph_t0_; }  // when the phase began (Over: the game ended)
  int game() const { return game_; }
  int score() const { return score_; }
  int misses() const { return miss_; }
  int keeper() const { return keeper_; }
  int bonusLeft() const { return bonus_left_; }
  bool newHi() const { return new_hi_; }
  uint16_t hi(int game) const { return hi_[game & 1]; }
  bool click() const { return click_; }
  bool turned(int lane) const { return turned_[lane]; }
  bool wreck(int lane) const { return wreck_[lane]; }
  uint8_t wavePhase() const { return wave_phase_; }
  int ships() const { return nships_; }
  const Ship &ship(int i) const { return ships_[i]; }

  // Tests: start a game now, as a title tap would; set the score.
  void start(int game, int64_t now);
  void testScore(int s) { score_ = s; }

 private:
  bool playing() const { return ph_ == Phase::Ready || ph_ == Phase::Run || ph_ == Phase::Crash || ph_ == Phase::Over; }
  float rnd() { return (float)(rng_() >> 8) * (1.0f / 16777216.0f); }
  void step(int64_t now);
  void endGame(int64_t now);
  void pause(int64_t now);
  void resume(int64_t now);
  void moveKeeper(int y, int64_t now);
  void beep(uint16_t hz, uint16_t ms, uint8_t count = 1, uint16_t gap = 0);
  void playSeq(const Tone *n, int count);
  bool soundBusy(int64_t now) const { return sq_i_ < sq_n_ || now - sq_next_ < 0; }
  void soundTick(int64_t now);

  Rng rng_;
  Phase ph_ = Phase::Title;
  int game_ = 0;
  int score_ = 0, miss_ = 0, keeper_ = 1, bonus_left_ = 0;
  uint16_t hi_[2] = {};
  bool click_ = true, new_hi_ = false;
  Ship ships_[MAX_SHIPS] = {};
  int nships_ = 0;
  bool turned_[LANES] = {}, wreck_[LANES] = {};
  uint8_t wave_phase_ = 0;
  int8_t last_spawn_lane_ = -1;
  int64_t next_tick_ = 0, ph_t0_ = 0, crash_until_ = 0, last_input_ = 0;
  int64_t pause_rem_ = 0;
  bool changed_ = false;
  Tone sq_[8];
  int sq_n_ = 0, sq_i_ = 0;
  int64_t sq_next_ = 0;
  Tone out_[4];
  int out_n_ = 0;
};

}  // namespace app::games
