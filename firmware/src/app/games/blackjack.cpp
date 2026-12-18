#include "blackjack.h"

namespace app::games {

namespace {
using Pose = Blackjack::Pose;
// The face the dealer keeps while saying it; Count = just talk.
constexpr Pose REACT[(int)Blackjack::Say::Count] = {
  Pose::Count, Pose::Count, Pose::Count, Pose::Smug, Pose::Sad,   Pose::Shock, Pose::Count, Pose::Smug,
  Pose::Sad,   Pose::Smug,  Pose::Count, Pose::Count, Pose::Count, Pose::Sad, Pose::Smug,  Pose::Count,
};
}  // namespace

Blackjack::Blackjack(Rng rng) : rng_(rng)
{
  for (int &l : last_line_) l = -1;
}

int Blackjack::total(const Hand &h, int n, bool *soft)
{
  int sum = 0, aces = 0;
  for (int i = 0; i < n && i < h.n; i++) {
    int r = rankOf(h.c[i]);
    if (r == 12) {
      aces++;
      sum += 1;
    } else {
      sum += r >= 8 ? 10 : r + 2;
    }
  }
  bool s = false;
  if (aces && sum + 10 <= 21) {
    sum += 10;
    s = true;
  }
  if (soft) *soft = s;
  return sum;
}

void Blackjack::newMatch()
{
  hands_done_ = p_wins_ = d_wins_ = 0;
  for (int8_t &r : res_) r = 0;
}

void Blackjack::shuffle()
{
  for (int i = 0; i < 52; i++) deck_[i] = i;
  for (int i = 51; i > 0; i--) {  // Fisher-Yates
    int j = (int)(rng_() % (uint32_t)(i + 1));
    int t = deck_[i];
    deck_[i] = deck_[j];
    deck_[j] = t;
  }
  deck_pos_ = 0;
}

void Blackjack::stackDeck(const int *cards, int n)
{
  if (n > 52) n = 52;
  deck_pos_ = 52 - n;
  for (int i = 0; i < n; i++) deck_[deck_pos_ + i] = cards[i];
}

void Blackjack::addCard(Hand &h, int64_t when)
{
  if (h.n >= MAX_CARDS) return;
  if (deck_pos_ >= 52) shuffle();
  h.c[h.n] = deck_[deck_pos_++];
  h.born[h.n] = when;
  h.n++;
}

void Blackjack::say(Say e, int64_t now)
{
  int n = LINES[(int)e];
  int i = (int)(rng_() % (uint32_t)n);
  if (n > 1 && i == last_line_[(int)e]) i = (i + 1) % n;
  last_line_[(int)e] = i;
  line_ev_ = (int)e;
  line_i_ = i;
  bubble_until_ = now + BUBBLE_MS;
  react_ = REACT[(int)e] == Pose::Count ? -1 : (int8_t)REACT[(int)e];
  nudge_ms_ = now;
}

Blackjack::Pose Blackjack::pose(int64_t now)
{
  if (bubbleOn(now)) {
    if (react_ >= 0) return (Pose)react_;
    return (now / 150) % 2 ? Pose::Idle : Pose::Talk;
  }
  if (ph_ == Phase::Over && p_wins_ != d_wins_) return p_wins_ > d_wins_ ? Pose::Sad : Pose::Smug;  // the result stays
  if (now >= blink_at_) {
    if (now - blink_at_ < 150) return Pose::Blink;
    blink_at_ = now + 3000 + rng_() % 2000;
  }
  return Pose::Idle;
}

void Blackjack::beep(int hz, int ms, int64_t now)
{
  if (tone_n_ < 4) tones_[tone_n_++] = { hz, ms };
  beep_quiet_until_ = now + ms + 250;
}

bool Blackjack::takeTone(Tone &t)
{
  if (!tone_n_) return false;
  t = tones_[0];
  for (int i = 1; i < tone_n_; i++) tones_[i - 1] = tones_[i];
  tone_n_--;
  return true;
}

void Blackjack::startJingle(bool big, int64_t now)
{
  static const int NOTES[8] = { 523, 659, 784, 1046, 1175, 1318, 1568, 2093 };
  jingle_n_ = big ? 8 : 4;
  for (int i = 0; i < jingle_n_; i++) {
    jingle_hz_[i] = NOTES[i];
    jingle_ms_[i] = big ? 80 : 100;
  }
  jingle_i_ = 0;
  jingle_next_ = now;
}

// The hand is over: score it, the dealer reacts.
void Blackjack::settle(int64_t now)
{
  hole_up_ = true;
  int pt = total(pl_, pl_.n), dt = total(dl_, dl_.n);
  bool pbj = natural(pl_), dbj = natural(dl_);
  if (pbj && dbj) out_ = Outcome::Push;
  else if (pbj) out_ = Outcome::Blackjack;
  else if (dbj) out_ = Outcome::DealerBlackjack;
  else if (pt > 21) out_ = Outcome::Bust;
  else if (dt > 21) out_ = Outcome::DealerBust;
  else if (pt > dt) out_ = Outcome::Win;
  else if (pt < dt) out_ = Outcome::Lose;
  else out_ = Outcome::Push;
  int8_t r = (out_ == Outcome::Blackjack || out_ == Outcome::DealerBust || out_ == Outcome::Win) ? 1
             : out_ == Outcome::Push                                                          ? 0
                                                                                              : -1;
  if (hands_done_ < HANDS) res_[hands_done_++] = r;
  if (r > 0) p_wins_++;
  else if (r < 0) d_wins_++;
  ph_ = Phase::Result;
  result_ms_ = now;
  lock_until_ = now + 350;
  switch (out_) {
    case Outcome::Blackjack: say(Say::PlayerBj, now); startJingle(true, now); break;
    case Outcome::DealerBust: say(Say::DealerBust, now); startJingle(false, now); break;
    case Outcome::Win: say(Say::PlayerWin, now); startJingle(false, now); break;
    case Outcome::Push: say(Say::Push, now); beep(440, 90, now); break;
    case Outcome::Bust: say(Say::PlayerBust, now); beep(196, 140, now); break;
    case Outcome::DealerBlackjack: say(Say::DealerBj, now); beep(196, 140, now); break;
    default: say(Say::DealerWin, now); beep(196, 140, now); break;
  }
}

// The tenth hand is in: the match result.
void Blackjack::endMatch(int64_t now)
{
  ph_ = Phase::Over;
  result_ms_ = now;
  lock_until_ = now + 600;
  jingle_n_ = 0;
  if (p_wins_ > d_wins_) {
    say(Say::MatchWin, now);
    startJingle(true, now);
  } else if (p_wins_ < d_wins_) {
    say(Say::MatchLose, now);
    beep(165, 260, now);
  } else {
    say(Say::MatchDraw, now);
    beep(440, 120, now);
  }
  bubble_until_ = now + 3000;
}

// The player is done (stand, 21): the dealer turns the hole card and draws.
void Blackjack::dealerTurn(int64_t now)
{
  ph_ = Phase::Dealer;
  phase_ms_ = now;
  hole_up_ = false;
  dealer_next_ms_ = now + 450;  // a beat before the hole card turns
  lock_until_ = dealer_next_ms_;
}

void Blackjack::deal(int64_t now)
{
  bool shuffled = false;
  if (52 - deck_pos_ < 15) {
    shuffle();
    shuffled = true;
  }
  out_ = Outcome::None;
  hole_up_ = false;
  pl_.n = dl_.n = 0;
  addCard(pl_, now + 80);
  addCard(dl_, now + 80 + DEAL_GAP);
  addCard(pl_, now + 80 + 2 * DEAL_GAP);
  addCard(dl_, now + 80 + 3 * DEAL_GAP);
  ph_ = Phase::Deal;
  phase_ms_ = now + 80 + 3 * DEAL_GAP + SLIDE_MS + 120;  // the deal is over
  lock_until_ = phase_ms_;
  jingle_n_ = 0;
  say(shuffled ? Say::Shuffle : Say::Deal, now);
}

void Blackjack::hit(int64_t now)
{
  addCard(pl_, now);
  beep(520, 18, now);
  int t = total(pl_, pl_.n);
  lock_until_ = now + SLIDE_MS + 100;
  if (t > 21) {
    phase_ms_ = lock_until_;  // see the card land, then the result
    ph_ = Phase::Dealer;
    dealer_next_ms_ = 0;  // nothing to draw
    return;
  }
  if (t == 21) {
    phase_ms_ = lock_until_;
    ph_ = Phase::Dealer;
    dealer_next_ms_ = lock_until_;
    hole_up_ = false;
    return;
  }
  say(Say::Hit, now);
}

void Blackjack::stand(int64_t now)
{
  dealerTurn(now);
  beep(330, 25, now);
}

// Deal the next hand, show the match result after the tenth, or start a new match.
void Blackjack::dealAction(int64_t now)
{
  if (locked(now)) return;
  if (ph_ == Phase::Over) {
    newMatch();
    deal(now);
  } else if (ph_ == Phase::Result && hands_done_ >= HANDS) {
    endMatch(now);
  } else if (ph_ == Phase::Start || ph_ == Phase::Result) {
    deal(now);
  }
}

// On your turn one knock = stand, two = hit; between hands any knock deals.
void Blackjack::knockAction(int n, int64_t now)
{
  if (locked(now)) return;
  last_input_ms_ = now;
  if (ph_ == Phase::Player) {
    if (n >= 2) hit(now);
    else stand(now);
  } else {
    dealAction(now);
  }
}

void Blackjack::enter(int64_t now)
{
  for (int &l : last_line_) l = -1;
  if (ph_ == Phase::Deal || ph_ == Phase::Player || ph_ == Phase::Dealer) {
    // back in the middle of a hand: the cards stay on the table, the dealer carries on
    for (int i = 0; i < pl_.n; i++) pl_.born[i] = now - 1000;
    for (int i = 0; i < dl_.n; i++) dl_.born[i] = now - 1000;
    if (ph_ == Phase::Deal) ph_ = Phase::Player;
    if (ph_ == Phase::Dealer) {
      dealer_next_ms_ = now + 400;
      hole_up_ = false;
    }
  } else if (ph_ == Phase::Over) {  // a finished match: a new one
    newMatch();
    ph_ = Phase::Start;
  }
  lock_until_ = now + 300;
  touching_ = false;
  knock_n_ = 0;
  jingle_n_ = 0;
  tone_n_ = 0;
  last_input_ms_ = now;
  nudge_ms_ = now;
  blink_at_ = now + 2000 + rng_() % 2000;
  line_ev_ = -1;
  bubble_until_ = 0;
  react_ = -1;
  if (ph_ == Phase::Start) {
    say(Say::Start, now);
    bubble_until_ = now + 3000;
  }
}

void Blackjack::input(int64_t now)
{
  last_input_ms_ = now;
  nudge_ms_ = now;
}

void Blackjack::poke(int64_t now)
{
  if (!bubbleOn(now)) say(Say::Poke, now);
}

void Blackjack::press(int64_t now, Button b)
{
  if (locked(now)) return;
  if (ph_ == Phase::Start || ph_ == Phase::Result || ph_ == Phase::Over) {
    if (b == Button::Main) dealAction(now);
  } else if (ph_ == Phase::Player) {
    if (b == Button::Hit) hit(now);
    else if (b == Button::Stand) stand(now);
  }
}

void Blackjack::touch(bool down, int64_t now)
{
  touching_ = down;
  if (down) {
    last_down_ms_ = now;
    knock_n_ = 0;  // a finger on the glass settles it: no knock action after a tap
  } else {
    last_up_ms_ = now;
  }
}

// Is the touch driver's last edge within 250 ms of t?
bool Blackjack::touchNear(int64_t t) const
{
  int64_t d = last_down_ms_ - t, u = last_up_ms_ - t;
  return touching_ || (d > -250 && d < 250) || (u > -250 && u < 250);
}

// A knock that comes while a beep shakes the case, while the cards are moving or between the hand's phases is dropped
// (a double knock between hands deals once; its second knock lands in the deal and is gone).
void Blackjack::knock(int64_t now)
{
  bool listen = now > beep_quiet_until_ && !locked(now) &&
                (ph_ == Phase::Player || ph_ == Phase::Start || ph_ == Phase::Result || ph_ == Phase::Over);
  if (!listen) return;
  if (knock_n_ == 1 && now - knock_t_[0] <= KNOCK_PAIR_MS) {
    knock_t_[1] = now;
    knock_n_ = 2;
  } else if (knock_n_ == 0) {
    knock_t_[0] = now;
    knock_n_ = 1;
  }
}

bool Blackjack::tick(int64_t now)
{
  bool changed = false;
  // A knock lands slightly before the touch driver reports the finger (30 ms polling): it is acted on KNOCK_TOUCH_MS
  // late at the earliest, so touchNear() can tell a real knock from a finger landing on the glass.
  if (knock_n_) {
    int64_t since0 = now - knock_t_[0], last = knock_t_[knock_n_ - 1];
    bool finger = touchNear(knock_t_[0]) || (knock_n_ == 2 && touchNear(knock_t_[1]));
    int n = 0;
    if (ph_ != Phase::Player) n = since0 >= KNOCK_TOUCH_MS ? 1 : 0;  // between hands: deal now
    else if (knock_n_ == 2) n = now - last >= KNOCK_TOUCH_MS ? 2 : 0;  // a pair: hit
    else if (since0 > KNOCK_PAIR_MS) n = 1;                            // no second knock came: stand
    if (n) {
      knock_n_ = 0;
      changed = true;
      if (!finger) knockAction(n, now);
    }
  }
  if (ph_ == Phase::Deal && now >= phase_ms_) {
    // the deal is down: a blackjack ends the hand at once, otherwise it is your turn
    if (natural(pl_) || natural(dl_)) settle(now);
    else ph_ = Phase::Player;
    changed = true;
  }
  if (ph_ == Phase::Dealer && now >= phase_ms_) {
    if (total(pl_, pl_.n) > 21) {  // the player busted: no draw, show it
      settle(now);
      changed = true;
    } else if (dealer_next_ms_ && now >= dealer_next_ms_) {
      if (!hole_up_) {  // turn the hole card
        hole_up_ = true;
        beep(440, 18, now);
        dealer_next_ms_ = now + 650;
      } else if (total(dl_, dl_.n) < 17) {  // stands on every 17
        addCard(dl_, now);
        beep(520, 18, now);
        dealer_next_ms_ = now + 700;
      } else {
        dealer_next_ms_ = 0;
        settle(now);
      }
      changed = true;
    }
  }
  if (ph_ == Phase::Result && hands_done_ >= HANDS && now - result_ms_ > OVER_MS) {  // the match is over
    endMatch(now);
    changed = true;
  }
  // the dealer gets bored
  if ((ph_ == Phase::Start || ph_ == Phase::Player || (ph_ == Phase::Result && hands_done_ < HANDS)) &&
      now - last_input_ms_ > IDLE_MS && now - nudge_ms_ > IDLE_MS && !bubbleOn(now)) {
    say(Say::Idle, now);
    changed = true;
  }
  if (jingle_n_ && jingle_i_ < jingle_n_ && now >= jingle_next_) {
    beep(jingle_hz_[jingle_i_], jingle_ms_[jingle_i_], now);
    jingle_next_ = now + jingle_ms_[jingle_i_] + 35;
    jingle_i_++;
  }
  return changed;
}

uint32_t Blackjack::frameMs(int64_t now) const
{
  bool anim = ph_ == Phase::Deal || ph_ == Phase::Dealer || bubbleOn(now) ||
              ((ph_ == Phase::Result || ph_ == Phase::Over) && now - result_ms_ < 2500);
  for (int i = 0; i < pl_.n && !anim; i++) anim = now - pl_.born[i] < SLIDE_MS + 50;
  for (int i = 0; i < dl_.n && !anim; i++) anim = now - dl_.born[i] < SLIDE_MS + 50;
  return anim ? 40 : 70;  // 70: still fine enough for the 150 ms blink
}

}  // namespace app::games
