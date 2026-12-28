#ifdef BOARD_TOUCH349

#include "GameBlackjack.h"
#include <stdio.h>
#include <esp_random.h>
#include <esp_timer.h>
#include "../../../app/games/blackjack.h"
#include "../../../core/state.h"
#include "../../../ui/screens/blackjack_screen.h"
#include "../../../ui/screens/screens.h"
#include "../../../app/motion/Motion.h"
#include "../../../app/radio/Radio.h"
#include "../../../ui/scenes/retro_scene.h"
#include "../../../app/settings/Settings.h"
#include "Theme.h"

// Blackjack ("21") against a cartoon dealer: the rules are app/games/blackjack (host-tested), the screen is
// ui/screens/blackjack_screen. This is the glue: the clock, the random source, the knock sensor, the speaker, the
// dealer's lines (translated here) and his sprites from the asset pack (dealer_<pose>_<theme>).

namespace {

using app::games::Blackjack;
using Ph = Blackjack::Phase;
using Out = Blackjack::Outcome;

Blackjack game(esp_random);

int64_t nowMs() { return esp_timer_get_time() / 1000; }

// ---------------------------------------------------------------------------------------------------------------------
// The dealer's lines
// ---------------------------------------------------------------------------------------------------------------------

struct Line {
  const char *en;
};

constexpr Line LINES_START[] = { { N_("Ten hands. Most wins takes it.") },
                             { N_("Ten hands, you and me.") } };
constexpr Line LINES_DEAL[] = { { N_("Cards are flying. Pray.") },
                            { N_("Let's see what luck brings.") },
                            { N_("Shuffled by hand. Mine.") } };
constexpr Line LINES_HIT[] = { { N_("Another one? Brave.") },
                           { N_("Greedy. I like it.") },
                           { N_("Knock knock. Who's there? A card.") } };
constexpr Line LINES_PBUST[] = { { N_("Busted! Delicious.") }, { N_("The house thanks you.") } };
constexpr Line LINES_DBUST[] = { { N_("Oh no... I busted.") }, { N_("That was not in the plan.") } };
constexpr Line LINES_PBJ[] = { { N_("Blackjack?! Who tipped you?") }, { N_("Okay, okay. Take it.") } };
constexpr Line LINES_PUSH[] = { { N_("A tie. Nobody cries.") }, { N_("Push. We call it friendship.") } };
constexpr Line LINES_DWIN[] = { { N_("The house always wins.") },
                            { N_("One more for the house.") },
                            { N_("Better luck next hand.") } };
constexpr Line LINES_PWIN[] = { { N_("Beginner's luck.") }, { N_("Enjoy it. It won't last.") }, { N_("Hm. I let you win.") } };
constexpr Line LINES_DBJ[] = { { N_("Blackjack. Sorry, not sorry.") } };
constexpr Line LINES_IDLE[] = { { N_("Hello? I have a family.") },
                            { N_("Decide. The house is getting cold.") },
                            { N_("Are you shy? Don't be.") } };
constexpr Line LINES_POKE[] = { { N_("Hands off the dealer.") }, { N_("Stop it. I'm ticklish.") } };
constexpr Line LINES_SHUFFLE[] = { { N_("New deck. Fresh start.") } };
constexpr Line LINES_MWIN[] = { { N_("You took the match. I need a holiday.") },
                            { N_("Fine. You win. This time.") } };
constexpr Line LINES_MLOSE[] = { { N_("The match is mine. As always.") },
                             { N_("Better luck next match.") } };
constexpr Line LINES_MDRAW[] = { { N_("A draw. Rematch?") } };

struct Table {
  const Line *l;
  int n;
};
#define TABLE(a) { a, (int)(sizeof(a) / sizeof(a[0])) }
constexpr Table TABLES[(int)Blackjack::Say::Count] = {
  TABLE(LINES_START), TABLE(LINES_DEAL), TABLE(LINES_HIT),  TABLE(LINES_PBUST),   TABLE(LINES_DBUST), TABLE(LINES_PBJ),
  TABLE(LINES_PUSH),  TABLE(LINES_DWIN), TABLE(LINES_PWIN), TABLE(LINES_DBJ),     TABLE(LINES_IDLE),  TABLE(LINES_POKE),
  TABLE(LINES_SHUFFLE), TABLE(LINES_MWIN), TABLE(LINES_MLOSE), TABLE(LINES_MDRAW),
};
#undef TABLE

constexpr bool countsMatch()
{
  for (int i = 0; i < (int)Blackjack::Say::Count; i++)
    if (TABLES[i].n != Blackjack::LINES[i]) return false;
  return true;
}
static_assert(countsMatch(), "Blackjack::LINES must give each event's number of lines");

// The tile icon: a card with 21 on it.
const char *const ICON_21[] = { "..########..", ".#........#.", ".#.##..#..#.", ".##..###..#.", ".#...#.#..#.", ".#..#..#..#.",
                                ".#.#...#..#.", ".##....#..#.", ".########.#.", ".#........#.", ".#........#.", "..########.." };

// ---------------------------------------------------------------------------------------------------------------------
// The view
// ---------------------------------------------------------------------------------------------------------------------

const char *resultText(Out o)
{
  switch (o) {
    case Out::Blackjack: return T("BLACKJACK!");
    case Out::Win: return T("YOU WIN");
    case Out::DealerBust: return T("DEALER BUSTS");
    case Out::Push: return T("PUSH");
    case Out::Bust: return T("BUST");
    case Out::DealerBlackjack: return T("DEALER BLACKJACK");
    case Out::Lose: return T("DEALER WINS");
    default: return "";
  }
}

void cards(const Blackjack::Hand &h, bool hole_down, model::BlackjackView::Card *out, int64_t now)
{
  for (int i = 0; i < h.n; i++) {
    int64_t age = now - h.born[i];
    out[i].rank = (int8_t)Blackjack::rankOf(h.c[i]);
    out[i].suit = (int8_t)Blackjack::suitOf(h.c[i]);
    out[i].down = hole_down && i == 1;
    out[i].shown = age >= 0;
    out[i].slide = age >= Blackjack::SLIDE_MS ? 1.0f : age <= 0 ? 0.0f : (float)age / (float)Blackjack::SLIDE_MS;
  }
}

// A hand's total once its cards land: "17", soft "7/17"; the dealer's with the hole card down: the up card only.
void total(const Blackjack::Hand &h, int shown, int64_t now, std::string &text, bool &hot)
{
  int n = 0;
  for (int i = 0; i < h.n && i < shown; i++)
    if (now - h.born[i] >= Blackjack::SLIDE_MS / 2) n = i + 1;
  text.clear();
  hot = false;
  if (!n) return;
  bool soft;
  int t = Blackjack::total(h, n, &soft);
  char b[24];
  if (soft && t < 21) snprintf(b, sizeof(b), "%d/%d", t - 10, t);
  else snprintf(b, sizeof(b), "%d", t);
  text = b;
  hot = t >= 21;
}

void view(model::BlackjackView &v, int64_t now)
{
  using V = model::BlackjackView;
  Ph ph = game.phase();
  v.stage = ph == Ph::Start ? V::Stage::Start : ph == Ph::Over ? V::Stage::Over : V::Stage::Table;
  bool reveal = game.holeUp() || ph == Ph::Result;
  v.n_dealer = game.dealer().n;
  v.n_player = game.player().n;
  cards(game.dealer(), !reveal, v.dealer, now);
  cards(game.player(), false, v.player, now);
  total(game.dealer(), reveal ? game.dealer().n : 1, now, v.dealer_total, v.dealer_total_hot);
  total(game.player(), game.player().n, now, v.player_total, v.player_total_hot);
  int done = game.handsDone();
  int64_t since = now - game.resultMs();
  if (ph == Ph::Result && done > 0) {
    bool won = game.result(done - 1) > 0;
    bool flash = won && since < 1600 && (since / 200) % 2;
    v.result = resultText(game.outcome());
    v.result_hot = won && !flash;
  }
  v.player_wins = game.playerWins();
  v.dealer_wins = game.dealerWins();
  bool live = ph == Ph::Deal || ph == Ph::Player || ph == Ph::Dealer;
  for (int i = 0; i < V::HANDS; i++) {
    if (i < done) v.pips[i] = game.result(i) > 0 ? V::Pip::Won : game.result(i) < 0 ? V::Pip::Lost : V::Pip::Push;
    else v.pips[i] = live && i == done ? V::Pip::Live : V::Pip::Later;
  }
  v.you = T("YOU");
  v.house = T("HOUSE");
  bool unlocked = !game.locked(now);
  v.one_button = ph == Ph::Start || ph == Ph::Result || ph == Ph::Over;
  if (v.one_button) {
    v.main = ph == Ph::Over ? T("AGAIN") : (done >= Blackjack::HANDS ? T("RESULT") : T("DEAL"));
    v.buttons_on = unlocked;
  } else {
    v.hit = T("HIT");
    v.stand = T("STAND");
    v.buttons_on = ph == Ph::Player && unlocked;
  }
  v.stand_ring = game.oneKnock();
  if (game.bubbleOn(now)) v.bubble = T(TABLES[(int)game.lineEvent()].l[game.lineIndex()].en);
  v.pose = (uint8_t)game.pose(now);
  v.title = "21";
  v.hands = T("10 HANDS");
  int p = game.playerWins(), d = game.dealerWins();
  v.match = p > d ? T("YOU WIN") : (p < d ? T("HOUSE WINS") : T("DRAW"));
  bool flash = p > d && since < 2400 && (since / 200) % 2;
  v.match_hot = p > d ? flash : p < d;
}

const char *const POSE_NAMES[(int)Blackjack::Pose::Count] = { "idle", "blink", "talk", "smug", "sad", "shock" };

const char *themeKey()
{
  switch (theme::current()) {
    case theme::C64: return "c64";
    case theme::AMIGA: return "amiga";
    case theme::ATARI: return "atari";
    default: return "vfd";
  }
}

// The pose's sprite from the asset pack; a missing pose falls back to the idle one. No asset pack: no dealer.
void art(int pose, ui::screens::BlackjackArt &a)
{
  char name[24];
  snprintf(name, sizeof(name), "dealer_%s_%s", POSE_NAMES[pose], themeKey());
  const RetroSprite *sp = RetroSprite_Get(name);
  if (!sp) {
    snprintf(name, sizeof(name), "dealer_idle_%s", themeKey());
    sp = RetroSprite_Get(name);
  }
  a.id = pose;
  if (!sp) return;
  a.pal = sp->pal;
  a.idx = sp->idx;
  a.w = sp->w;
  a.h = sp->h;
  a.sx = sp->sx;
  a.sy = sp->sy;
  a.keyed = sp->keyed;
}

// ---------------------------------------------------------------------------------------------------------------------
// The app
// ---------------------------------------------------------------------------------------------------------------------

void playTones()
{
  Blackjack::Tone t;
  while (game.takeTone(t)) Radio_Beep(t.hz, t.ms);
}

void blackjackEnter()
{
  Motion_TakeKnock();  // forget old knocks
  game.enter(nowMs());
}

void blackjackExit() { game.exit(); }

bool blackjackGesture(Gesture g, int x, int y)
{
  if (g == Gesture::LongPress) return true;
  // Tap, and an up/down swipe too: a sloppy tap. (Left/right swipes are the framework's: back to the Play menu.)
  if (g != Gesture::Tap && g != Gesture::SwipeUp && g != Gesture::SwipeDown) return false;
  int64_t now = nowMs();
  game.input(now);
  state.dirty = true;
  bool one = game.phase() != Ph::Deal && game.phase() != Ph::Player && game.phase() != Ph::Dealer;
  switch (ui::screens::blackjackSpot(x, y, one)) {
    case ui::screens::BlackjackSpot::Dealer: game.poke(now); break;
    case ui::screens::BlackjackSpot::Main: game.press(now, Blackjack::Button::Main); break;
    case ui::screens::BlackjackSpot::Hit: game.press(now, Blackjack::Button::Hit); break;
    case ui::screens::BlackjackSpot::Stand: game.press(now, Blackjack::Button::Stand); break;
    default: break;
  }
  playTones();
  return true;
}

void blackjackTouch(bool down, int, int) { game.touch(down, nowMs()); }

void blackjackTick()
{
  int64_t now = nowMs();
  if (Motion_TakeKnock()) {
    game.knock(now);
    state.dirty = true;
  }
  if (game.tick(now)) state.dirty = true;
  playTones();
}

uint32_t blackjackFrameMs() { return game.frameMs(nowMs()); }

bool blackjackShow()
{
  int64_t now = nowMs();
  model::BlackjackView v;
  view(v, now);
  ui::screens::BlackjackArt a;
  art(v.pose, a);
  return ui::screens::blackjack(v, a);
}

}  // namespace

const App APP_BLACKJACK = { "blackjack", N_("21"), ICON_21, 12, true, true, blackjackEnter, blackjackExit, blackjackGesture, blackjackTick,
                            blackjackFrameMs, nullptr, nullptr, blackjackTouch, nullptr, blackjackShow };

#endif
