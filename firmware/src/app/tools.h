#pragma once

// The five tools of the Tools page (level, coin, breathe, score, lamp): the rules only. No clock, no sound, no NVS, no
// sensors: the caller passes the time (ms, monotonic), the readings and the random bits, and acts on what the calls
// return (beep, save, redraw, brightness). Runs in the UI task. The screens draw from what the getters give.

#include <cstdint>

namespace app {

// Spirit level. Angles in degrees: ax the tilt of the long axis; ay of the other one, which lying flat is the short
// edge and standing on the long edge the lean towards or away from you.
struct Tilt {
  float ax = 0, ay = 0;
  bool flat = true;
};
Tilt tiltFromGravity(float gx, float gy, float gz);

class Level {
 public:
  static constexpr float LEVEL_DEG = 0.5f;
  static constexpr int64_t NOTE_MS = 1800;

  void load(float zero_x, float zero_y);  // the saved zero
  void enter() { note_until_ = 0; }
  // Tap: the current raw tilt counts as level from now on. Hold: back to the true level. The caller saves zeroX/Y.
  void setZero(const Tilt &raw, int64_t now);
  void clearZero(int64_t now);
  Tilt relative(const Tilt &raw) const { return { raw.ax - zero_x_, raw.ay - zero_y_, raw.flat }; }
  static bool isLevel(const Tilt &t);
  float zeroX() const { return zero_x_; }
  float zeroY() const { return zero_y_; }
  // The "zero set" / "zero cleared" note: shown until NOTE_MS after the gesture.
  bool note(int64_t now) const { return now < note_until_; }
  bool noteCleared() const { return note_clear_; }

 private:
  float zero_x_ = 0, zero_y_ = 0;
  int64_t note_until_ = 0;
  bool note_clear_ = false;
};

// Coin toss: a flip lasts FLIP_MS and lands on the face chosen when it started.
class Coin {
 public:
  static constexpr int64_t FLIP_MS = 1000;
  static constexpr int64_t ENTER_COOL_MS = 600, LAND_COOL_MS = 800;
  static constexpr float SHAKE = 0.55f;

  void enter(int64_t now);
  // Starts a flip (tap, or a shake out of the cool-down); tails: the face it will land on. False while flipping.
  bool flip(int64_t now, bool tails);
  // Lands a flip whose time is up (returns true once: the caller beeps), or starts one on a shake.
  bool tick(int64_t now, float shake, bool tails);
  void reset();  // hold: the counts and the last face cleared
  bool flipping() const { return flipping_; }
  int lastFace() const { return last_face_; }  // -1 none yet, 0 heads, 1 tails
  uint16_t count(int face) const { return count_[face & 1]; }

  // The coin's look at now: c the cosine of its turn (its height is |c| of its width), face up, hop in px.
  struct Pose {
    float c = 1, hop = 0;
    int face = 0;
  };
  Pose pose(int64_t now) const;

 private:
  bool flipping_ = false;
  int64_t start_ = 0, cool_ = 0;
  int result_ = 0, last_face_ = -1;
  uint16_t count_[2] = { 0, 0 };
};

// Box breathing: in, hold, out, hold, PHASE_MS each.
class Breathe {
 public:
  static constexpr uint32_t PHASE_MS = 4000;

  void enter();
  // Tap: run / pause. True when it starts running (the caller beeps the phase's tone if the beep is on).
  bool toggle(int64_t now);
  void toggleBeep() { beep_ = !beep_; }
  // True when a new phase begins (the caller beeps its tone if the beep is on and redraws).
  bool tick(int64_t now);
  bool running() const { return running_; }
  bool beep() const { return beep_; }
  int phase() const { return phase_; }  // 0 in, 1 hold, 2 out, 3 hold
  int cycles() const { return cycles_; }
  uint32_t elapsed() const { return elapsed_; }
  int secondsLeft() const { return 4 - (int)(elapsed_ / 1000); }
  bool fresh() const { return !running_ && !phase_ && !elapsed_ && !cycles_; }
  // The box's side between small and big, eased through the in and out phases.
  int size(int small, int big) const;
  static int toneHz(int phase);

 private:
  bool running_ = false, beep_ = true;
  int phase_ = 0, cycles_ = 0;
  uint32_t elapsed_ = 0;
  int64_t last_ = 0;
};

// Scoreboard: two sides 0..99; the reset key needs a second tap within ARM_MS.
class Score {
 public:
  static constexpr int64_t ARM_MS = 2000;
  enum class Tap : uint8_t { Point, Armed, Reset };

  // A tap on a side (0 left, 1 right) or, reset_key, on the reset key.
  Tap tap(int side, bool reset_key, int64_t now);
  void hold(int side, bool reset_key);  // a point off (nothing on the reset key)
  // True when the arming runs out (the caller redraws).
  bool tick(int64_t now);
  bool armed(int64_t now) const { return armed_until_ && now < armed_until_; }
  bool arming() const { return armed_until_ != 0; }
  uint8_t points(int side) const { return points_[side & 1]; }

 private:
  uint8_t points_[2] = { 0, 0 };
  int64_t armed_until_ = 0;
};

// Lamp: a color from the list (the last one cycles the hue), its name shown for a moment after each change. The names
// are the presentation's (in the order of COLORS).
class Lamp {
 public:
  static constexpr int64_t NAME_MS = 1500;
  struct Color {
    uint8_t r, g, b;
  };
  static const Color COLORS[];
  static const int COUNT;

  void enter(int64_t now) { name_until_ = now + NAME_MS; }
  void tap(int64_t now);  // the next color
  // True when the name's time runs out (the caller redraws).
  bool tick(int64_t now);
  bool nameShown(int64_t now) const { return name_until_ && now < name_until_; }
  int index() const { return idx_; }
  bool rainbow() const { return idx_ == COUNT - 1; }
  // 0xRRGGBB at now (the rainbow turns once in 16.2 s).
  uint32_t rgb(int64_t now) const;
  // Whether the name reads in black (light colors) or white.
  bool darkInk() const;
  // Brightness steps for a swipe up / down, in tens, 5 % at the bottom.
  static int brighter(int pct);
  static int dimmer(int pct);

 private:
  int idx_ = 0;
  int64_t name_until_ = 0;
};

}  // namespace app
