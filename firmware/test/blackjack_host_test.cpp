// Host test for app/games/blackjack.h: scoring, the dealer's rules, the 10-hand match, the reshuffle, knocks and the
// dealer's lines. Pure logic with injected time and random source.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/blackjack_test firmware/test/blackjack_host_test.cpp firmware/src/app/games/blackjack.cpp && /tmp/blackjack_test

#include "app/games/blackjack.h"
#include <cstdio>
#include <initializer_list>

using app::games::Blackjack;
using Ph = Blackjack::Phase;
using Out = Blackjack::Outcome;
using Say = Blackjack::Say;

static int fails = 0;
#define CHECK(cond, ...)                                   \
  do {                                                     \
    if (!(cond)) {                                         \
      fails++;                                             \
      std::printf("FAIL line %d: %s: ", __LINE__, #cond); \
      std::printf(__VA_ARGS__);                            \
      std::printf("\n");                                   \
    }                                                      \
  } while (0)

static uint32_t seed = 1;
static uint32_t lcg()
{
  seed = seed * 1664525u + 1013904223u;
  return seed >> 8;
}

// rank: 2..10 as the number, 11 J, 12 Q, 13 K, 14 A
static int card(int rank, int suit = 0) { return suit * 13 + (rank - 2); }
constexpr int A = 14, K = 13;

static Blackjack::Hand hand(std::initializer_list<int> ranks)
{
  Blackjack::Hand h;
  for (int r : ranks) h.c[h.n++] = card(r);
  return h;
}

// A table whose next cards are: player, dealer, player, dealer, then the rest (padded to 20 so the deal does not
// reshuffle them away).
struct Table {
  Blackjack b{ lcg };
  int64_t now = 0;
  void stack(std::initializer_list<int> ranks)
  {
    int d[20], n = 0;
    for (int r : ranks) {
      d[n] = card(r, n % 4);
      n++;
    }
    for (; n < 20; n++) d[n] = card(2 + n % 3, 3);  // small filler
    b.stackDeck(d, n);
  }
  void run(int64_t until)  // ticks every 10 ms
  {
    while (now < until) {
      now += 10;
      b.tick(now);
    }
  }
  void deal()
  {
    b.press(now, Blackjack::Button::Main);
    run(now + 1700);  // the deal is down, a natural settled
  }
  void drain()
  {
    Blackjack::Tone t;
    while (b.takeTone(t)) {
    }
  }
};

static void scoring()
{
  bool soft;
  auto h = hand({ A, K });
  CHECK(Blackjack::total(h, 2, &soft) == 21 && soft && Blackjack::natural(h), "A K is a natural");
  h = hand({ A, A, 9 });
  CHECK(Blackjack::total(h, 3, &soft) == 21 && soft && !Blackjack::natural(h), "A A 9: soft 21, not a natural");
  h = hand({ A, 5, K });
  CHECK(Blackjack::total(h, 3, &soft) == 16 && !soft, "A 5 K: hard 16");
  h = hand({ 10, 6, K });
  CHECK(Blackjack::total(h, 3) == 26, "bust");
  CHECK(Blackjack::total(h, 1) == 10, "first card only");
  h = hand({ 11, 12 });
  CHECK(Blackjack::total(h, 2) == 20, "faces count 10");
  h = hand({ A, A, A, A, 7 });
  CHECK(Blackjack::total(h, 5, &soft) == 21 && soft, "four aces and a 7");
}

static Out handOutcome(std::initializer_list<int> ranks, bool hit_first = false)
{
  Table t;
  t.b.enter(0);
  t.now = 400;
  t.stack(ranks);
  t.deal();
  if (t.b.phase() == Ph::Player) {
    if (hit_first) t.b.press(t.now, Blackjack::Button::Hit);
    if (t.b.phase() == Ph::Player) t.b.press(t.now + 400, Blackjack::Button::Stand);
    t.run(t.now + 5000);
  }
  return t.b.phase() == Ph::Result ? t.b.outcome() : Out::None;
}

static void settling()
{
  CHECK(handOutcome({ A, K, K, A }) == Out::Push, "both naturals push");
  CHECK(handOutcome({ A, 9, K, 9 }) == Out::Blackjack, "player natural");
  CHECK(handOutcome({ 9, A, 9, K }) == Out::DealerBlackjack, "dealer natural");
  CHECK(handOutcome({ 10, 10, 8, 7 }) == Out::Win, "18 beats 17");
  CHECK(handOutcome({ 10, 10, 7, 8 }) == Out::Lose, "17 loses to 18");
  CHECK(handOutcome({ 10, 10, 8, 8 }) == Out::Push, "18 = 18");
  CHECK(handOutcome({ 10, 10, 9, 6, K }) == Out::DealerBust, "dealer draws on 16 and busts");
  CHECK(handOutcome({ 10, 10, 6, 7, K }, true) == Out::Bust, "player hits 16 and busts");
}

static void dealerRules()
{
  {  // stands on soft 17
    Table t;
    t.b.enter(0);
    t.now = 400;
    t.stack({ 10, 6, 8, A, 5 });
    t.deal();
    CHECK(t.b.phase() == Ph::Player, "your turn");
    CHECK(!t.b.holeUp(), "the hole card is down");
    t.b.press(t.now, Blackjack::Button::Stand);
    CHECK(t.b.phase() == Ph::Dealer, "stand: the dealer's turn");
    t.run(t.now + 3000);
    CHECK(t.b.dealer().n == 2 && t.b.outcome() == Out::Win, "soft 17 stands: 18 wins (n %d)", t.b.dealer().n);
  }
  {  // draws to 17 or more
    Table t;
    t.b.enter(0);
    t.now = 400;
    t.stack({ 10, 2, 9, 3, 2, 2, 2, 5 });  // the dealer: 2 3 2 2 2 = 11, then 5 = 16, ... (filler continues)
    t.deal();
    t.b.press(t.now, Blackjack::Button::Stand);
    t.run(t.now + 10000);
    int dt = Blackjack::total(t.b.dealer(), t.b.dealer().n);
    CHECK(dt >= 17 && t.b.phase() == Ph::Result, "the dealer draws until 17 (%d, %d cards)", dt, t.b.dealer().n);
  }
  {  // the player's bust: the dealer draws nothing
    Table t;
    t.b.enter(0);
    t.now = 400;
    t.stack({ 10, 2, 6, 3, K });
    t.deal();
    t.b.press(t.now, Blackjack::Button::Hit);
    CHECK(t.b.player().n == 3, "hit takes a card");
    t.run(t.now + 2000);
    CHECK(t.b.outcome() == Out::Bust && t.b.dealer().n == 2, "bust: no dealer draw");
  }
  {  // 21 after a hit: the dealer plays at once
    Table t;
    t.b.enter(0);
    t.now = 400;
    t.stack({ 10, 10, 5, 7, 6 });
    t.deal();
    t.b.press(t.now, Blackjack::Button::Hit);
    CHECK(t.b.phase() == Ph::Dealer, "21: the dealer's turn without a stand");
    t.run(t.now + 3000);
    CHECK(t.b.outcome() == Out::Win, "21 beats 17");
  }
}

static void match()
{
  Table t;
  t.b.enter(0);
  CHECK(t.b.phase() == Ph::Start && t.b.bubbleOn(0) && t.b.lineEvent() == Say::Start, "the dealer greets");
  t.now = 400;
  for (int hnd = 0; hnd < Blackjack::HANDS; hnd++) {
    CHECK(t.b.phase() == Ph::Start || t.b.phase() == Ph::Result, "between hands (%d)", hnd);
    t.deal();
    if (t.b.phase() == Ph::Player) t.b.press(t.now, Blackjack::Button::Stand);
    t.run(t.now + 6000);
    CHECK(t.b.phase() == Ph::Result || (hnd == 9 && t.b.phase() == Ph::Over), "hand %d settled", hnd);
    CHECK(t.b.handsDone() == hnd + 1, "hands %d", t.b.handsDone());
  }
  int sum = 0;
  for (int i = 0; i < Blackjack::HANDS; i++) sum += t.b.result(i) > 0 ? 1 : 0;
  CHECK(sum == t.b.playerWins(), "the pips add up");
  CHECK(t.b.playerWins() + t.b.dealerWins() <= 10, "a push counts for nobody");
  CHECK(t.b.phase() == Ph::Over, "after the tenth hand the match result shows by itself");
  Say s = t.b.lineEvent();
  CHECK(s == Say::MatchWin || s == Say::MatchLose || s == Say::MatchDraw, "a match line");
  t.b.press(t.now + 1000, Blackjack::Button::Main);
  CHECK(t.b.phase() == Ph::Deal && t.b.handsDone() == 0, "AGAIN: a new match");
  // leaving after a finished match starts over on return
  t.run(t.now + 7000);
  t.b.enter(t.now);
  CHECK(t.b.phase() != Ph::Deal, "back mid-hand: the deal is done");
}

static void reshuffle()
{
  Table t;
  t.b.enter(0);
  t.now = 400;
  int d[14];
  for (int i = 0; i < 14; i++) d[i] = card(2 + i % 9, i % 4);
  t.b.stackDeck(d, 14);
  t.b.press(t.now, Blackjack::Button::Main);
  CHECK(t.b.lineEvent() == Say::Shuffle, "fewer than 15 cards: a fresh deck");
  Table u;
  u.b.enter(0);
  u.now = 400;
  u.stack({ 10, 10, 8, 7 });
  u.b.press(u.now, Blackjack::Button::Main);
  CHECK(u.b.lineEvent() == Say::Deal, "20 cards left: no shuffle");
  // the shuffled deck is a permutation
  Table v;
  bool seen[52] = {};
  int dups = 0;
  for (int round = 0; round < 13; round++) {
    v.b.enter(v.now);
    v.now += 400;
    v.b.press(v.now, Blackjack::Button::Main);
    for (int i = 0; i < 2; i++) {
      for (const Blackjack::Hand *h : { &v.b.player(), &v.b.dealer() }) {
        if (seen[h->c[i]]) dups++;
        seen[h->c[i]] = true;
      }
    }
    v.run(v.now + 2000);
    if (v.b.phase() == Ph::Player) v.b.press(v.now, Blackjack::Button::Stand);
    v.run(v.now + 6000);
    if (round == 1) break;  // the second deal still comes from the same deck: 8 distinct cards
  }
  CHECK(dups == 0, "no card twice in one deck (%d)", dups);
}

static void knocks()
{
  {  // one knock: stand, after the pair window
    Table t;
    t.b.enter(0);
    t.now = 400;
    t.stack({ 10, 10, 6, 7 });
    t.deal();
    t.b.knock(t.now);
    t.run(t.now + 300);
    CHECK(t.b.phase() == Ph::Player && t.b.oneKnock(), "waiting for a second knock");
    t.run(t.now + 200);
    CHECK(t.b.phase() == Ph::Dealer, "no second knock: stand");
  }
  {  // a pair: hit
    Table t;
    t.b.enter(0);
    t.now = 400;
    t.stack({ 10, 10, 2, 7, 3 });
    t.deal();
    int64_t k = t.now;
    t.b.knock(k);
    t.run(k + 200);
    t.b.knock(t.now);
    t.run(t.now + Blackjack::KNOCK_TOUCH_MS + 20);
    CHECK(t.b.player().n == 3 && t.b.phase() == Ph::Player, "two knocks: hit (%d)", t.b.player().n);
  }
  {  // the finger landing on the glass is not a knock
    Table t;
    t.b.enter(0);
    t.now = 400;
    t.stack({ 10, 10, 6, 7 });
    t.deal();
    t.b.knock(t.now);
    t.b.touch(true, t.now + 60);
    t.b.touch(false, t.now + 120);
    t.run(t.now + 600);
    CHECK(t.b.phase() == Ph::Player && t.b.player().n == 2, "a tap is no knock");
    t.b.knock(t.now);  // a lift edge within 250 ms of the knock
    t.b.touch(false, t.now + 100);
    t.run(t.now + 600);
    CHECK(t.b.phase() == Ph::Player, "a knock next to a finger edge is dropped");
  }
  {  // a beep shakes the case
    Table t;
    t.b.enter(0);
    t.now = 400;
    t.stack({ 10, 10, 2, 7, 3 });
    t.deal();
    t.b.press(t.now, Blackjack::Button::Hit);  // beeps 18 ms; quiet 268 ms; lock 300 ms
    t.run(t.now + 310);
    Blackjack::Tone tone;
    CHECK(t.b.takeTone(tone) && tone.hz == 520 && tone.ms == 18, "the hit click");
    t.b.knock(t.now - 50);  // inside the quiet window
    t.run(t.now + 600);
    CHECK(t.b.phase() == Ph::Player, "a knock during a beep is ignored");
  }
  {  // between hands a knock deals
    Table t;
    t.b.enter(0);
    t.now = 400;
    t.stack({ 10, 10, 6, 7 });
    t.b.knock(t.now);
    t.run(t.now + Blackjack::KNOCK_TOUCH_MS + 10);
    CHECK(t.b.phase() == Ph::Deal, "a knock deals");
  }
}

static void dealerTalk()
{
  Table t;
  t.b.enter(0);
  t.now = 4000;
  int last = -1, repeats = 0;
  for (int i = 0; i < 40; i++) {
    t.now += Blackjack::BUBBLE_MS + 10;
    t.b.poke(t.now);
    CHECK(t.b.lineEvent() == Say::Poke && t.b.lineIndex() < Blackjack::LINES[(int)Say::Poke], "a poke line");
    if (t.b.lineIndex() == last) repeats++;
    last = t.b.lineIndex();
    CHECK(t.b.pose(t.now) == Blackjack::Pose::Talk || t.b.pose(t.now) == Blackjack::Pose::Idle, "talks");
  }
  CHECK(repeats == 0, "never the same line twice in a row (%d)", repeats);
  int at = (int)t.b.lineIndex();
  t.b.poke(t.now + 100);
  CHECK((int)t.b.lineIndex() == at, "no new line while the bubble shows");

  // the player's bust: smug
  Table u;
  u.b.enter(0);
  u.now = 400;
  u.stack({ 10, 2, 6, 3, K });
  u.deal();
  u.b.press(u.now, Blackjack::Button::Hit);
  u.run(u.now + 400);
  CHECK(u.b.lineEvent() == Say::PlayerBust && u.b.pose(u.now) == Blackjack::Pose::Smug, "smug at your bust");
  // idle nudge
  u.drain();
  u.b.press(u.now + 1000, Blackjack::Button::Main);
  u.run(u.now + 1700);
  u.run(u.now + Blackjack::IDLE_MS + 100);
  CHECK(u.b.lineEvent() == Say::Idle || u.b.phase() == Ph::Result, "the dealer gets bored on your turn");
  // the blink: within 5 s of idle face there is a blink
  Table v;
  v.b.enter(0);
  bool blinked = false;
  for (int64_t ms = 3100; ms < 12000; ms += 10) blinked |= v.b.pose(ms) == Blackjack::Pose::Blink;
  CHECK(blinked, "blinks");
}

static void tones()
{
  Table t;
  t.b.enter(0);
  t.now = 400;
  t.stack({ A, 9, K, 9 });
  t.b.press(t.now, Blackjack::Button::Main);
  int n = 0, first = 0, lastHz = 0;
  Blackjack::Tone tone;
  for (int64_t end = t.now + 3000; t.now < end;) {  // the caller plays each tone as it comes
    t.now += 10;
    t.b.tick(t.now);
    while (t.b.takeTone(tone)) {
      if (!n) first = tone.hz;
      lastHz = tone.hz;
      n++;
    }
  }
  CHECK(n == 8 && first == 523 && lastHz == 2093, "the big jingle for a blackjack (%d tones, %d..%d)", n, first, lastHz);
}

int main()
{
  scoring();
  settling();
  dealerRules();
  match();
  reshuffle();
  knocks();
  dealerTalk();
  tones();
  std::printf(fails ? "blackjack: %d FAILED\n" : "blackjack: all passed\n", fails);
  return fails ? 1 : 0;
}
