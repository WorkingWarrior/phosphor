#pragma once

// Blackjack ("21") against a cartoon dealer: the rules only. A match of 10 hands; the side that wins more hands wins the
// match (a push counts for nobody, so a match can end level). No money, no bets. One 52-card deck, reshuffled when fewer
// than 15 cards are left. The dealer stands on every 17 (soft too); no double, no split, no insurance. A blackjack is
// just a won hand. The match lives in RAM: leave the app and come back, it carries on (a finished one starts over).
// Knocks on the table (the motion sensor): on your turn one knock is STAND and two quick knocks (within KNOCK_PAIR_MS)
// are HIT; between hands a knock deals. One knock waits out the pair window (the STAND button is ringed meanwhile); a
// missed second knock then stands, which never busts you. A knock that is just the finger landing on the glass is
// ignored.
// No clock, sound, sensors or text: the caller passes the time (ms, monotonic) and the random source, plays the tones
// takeTone() hands out and shows the dealer's line by its (event, index). Runs in the UI task.

#include <cstdint>

namespace app::games {

class Blackjack {
 public:
  static constexpr int HANDS = 10;
  static constexpr int MAX_CARDS = 10;
  static constexpr int64_t BUBBLE_MS = 2000;
  static constexpr int64_t DEAL_GAP = 260;   // between the cards of the deal
  static constexpr int64_t SLIDE_MS = 200;   // a card sliding in from the shoe
  static constexpr int64_t OVER_MS = 2200;   // the last hand's result shows this long before the match result
  static constexpr int64_t KNOCK_PAIR_MS = 450;
  static constexpr int64_t KNOCK_TOUCH_MS = 140;  // the touch driver reports a finger up to ~140 ms after its knock
  static constexpr int64_t IDLE_MS = 20000;

  enum class Phase : uint8_t { Start, Deal, Player, Dealer, Result, Over };
  enum class Outcome : uint8_t { None, Win, Lose, Push, Blackjack, Bust, DealerBust, DealerBlackjack };
  enum class Pose : uint8_t { Idle, Blink, Talk, Smug, Sad, Shock, Count };
  // What the dealer says something about; each has LINES[event] lines to pick from.
  enum class Say : uint8_t { Start, Deal, Hit, PlayerBust, DealerBust, PlayerBj, Push, DealerWin, PlayerWin, DealerBj,
                             Idle, Poke, Shuffle, MatchWin, MatchLose, MatchDraw, Count };
  static constexpr uint8_t LINES[(int)Say::Count] = { 2, 3, 3, 2, 2, 2, 2, 3, 3, 1, 3, 2, 1, 2, 2, 1 };
  enum class Button : uint8_t { Main, Hit, Stand };  // Main: DEAL / RESULT / AGAIN between hands

  struct Hand {
    int c[MAX_CARDS] = {};
    int64_t born[MAX_CARDS] = {};  // when the card starts sliding in
    int n = 0;
  };
  struct Tone {
    int hz = 0, ms = 0;
  };
  using Rng = uint32_t (*)();

  explicit Blackjack(Rng rng);

  static int suitOf(int card) { return card / 13; }  // 0 spades, 1 hearts, 2 diamonds, 3 clubs
  static int rankOf(int card) { return card % 13; }  // 0 = 2 ... 8 = 10, 9 = J, 10 = Q, 11 = K, 12 = A
  // Best total of the first n cards; soft: an ace counts as 11.
  static int total(const Hand &h, int n, bool *soft = nullptr);
  static bool natural(const Hand &h) { return h.n == 2 && total(h, 2) == 21; }

  void enter(int64_t now);  // back in the middle of a hand the cards stay; a finished match starts over
  void exit() { jingle_n_ = 0; }
  void input(int64_t now);  // any tap: the dealer is not bored
  void poke(int64_t now);   // a tap on the dealer
  void press(int64_t now, Button b);
  void touch(bool down, int64_t now);  // the finger on the glass (knock rejection)
  void knock(int64_t now);             // the motion sensor heard a knock
  bool tick(int64_t now);              // true = something changed

  bool takeTone(Tone &t);  // the next tone to play, if any

  Phase phase() const { return ph_; }
  Outcome outcome() const { return out_; }
  const Hand &player() const { return pl_; }
  const Hand &dealer() const { return dl_; }
  bool holeUp() const { return hole_up_; }
  bool locked(int64_t now) const { return now < lock_until_; }
  int handsDone() const { return hands_done_; }
  int playerWins() const { return p_wins_; }
  int dealerWins() const { return d_wins_; }
  int8_t result(int hand) const { return res_[hand]; }  // 1 you won, -1 the dealer, 0 push
  int64_t resultMs() const { return result_ms_; }
  bool oneKnock() const { return ph_ == Phase::Player && knock_n_ == 1; }  // STAND unless a second comes
  bool bubbleOn(int64_t now) const { return line_ev_ >= 0 && now < bubble_until_; }
  Say lineEvent() const { return (Say)line_ev_; }
  int lineIndex() const { return line_i_; }
  Pose pose(int64_t now);  // the dealer's face (advances the blink)
  uint32_t frameMs(int64_t now) const;

  // For tests: the deck order from here on (cards drawn in this order; a reshuffle replaces it).
  void stackDeck(const int *cards, int n);

 private:
  void newMatch();
  void shuffle();
  void addCard(Hand &h, int64_t when);
  void say(Say e, int64_t now);
  void beep(int hz, int ms, int64_t now);
  void startJingle(bool big, int64_t now);
  void settle(int64_t now);
  void endMatch(int64_t now);
  void dealerTurn(int64_t now);
  void deal(int64_t now);
  void hit(int64_t now);
  void stand(int64_t now);
  void dealAction(int64_t now);
  void knockAction(int n, int64_t now);
  bool touchNear(int64_t t) const;

  Rng rng_;
  Phase ph_ = Phase::Start;
  Outcome out_ = Outcome::None;
  int deck_[52] = {};
  int deck_pos_ = 52;  // all used: the first deal shuffles
  Hand pl_, dl_;
  bool hole_up_ = false;
  int64_t phase_ms_ = 0, lock_until_ = 0, last_input_ms_ = 0, dealer_next_ms_ = 0, result_ms_ = 0;
  int8_t res_[HANDS] = {};
  int hands_done_ = 0, p_wins_ = 0, d_wins_ = 0;
  // input
  bool touching_ = false;
  int64_t last_down_ms_ = -100000, last_up_ms_ = -100000;
  int64_t knock_t_[2] = {};
  int knock_n_ = 0;
  int64_t beep_quiet_until_ = 0;  // the speaker shakes the case: knocks are ignored while a beep plays and just after
  // the dealer
  int line_ev_ = -1, line_i_ = 0;
  int last_line_[(int)Say::Count];
  int64_t bubble_until_ = 0, blink_at_ = 0, nudge_ms_ = 0;
  int8_t react_ = -1;  // the pose held while the bubble shows, -1 = just talk
  // tones
  int jingle_hz_[8] = {}, jingle_ms_[8] = {}, jingle_n_ = 0, jingle_i_ = 0;
  int64_t jingle_next_ = 0;
  Tone tones_[4];
  int tone_n_ = 0;
};

}  // namespace app::games
