#include "views.h"
#include <cstdio>
#include "fener_segments.h"
#include "../app/games/blackjack.h"
#include "../app/games/fener.h"
#include "../app/games/runner.h"
#include "../app/tools.h"
#include "../app/alarm.h"
#include "../app/egg_timer.h"
#include "../app/weather/Weather.h"
#include <algorithm>
#include <cstring>
#include "../app/lang/Lang.h"
#include "../core/Str.h"

// Views built from app state (02 section 3). Each takes the state it shows and the time, so it runs on the host too.

namespace model {

// ---------------------------------------------------------------------------------------------------------------------
// Fener Bekcisi: which LCD segments are lit (ids: fener_segments.h, generated with the art by tools/fener_lcd.py)
// ---------------------------------------------------------------------------------------------------------------------

namespace {

using app::games::Fener;
using Ph = Fener::Phase;

constexpr uint8_t DIGIT[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };  // bit k = segment a..g
static_assert(fener_seg::SEG_COUNT <= FenerView::MAX_SEGS, "FenerView holds every segment");

void litDigits(bool *lit, uint8_t base, int v, bool lead_zeros)
{
  int d[3] = { v / 100 % 10, v / 10 % 10, v % 10 };
  for (int k = 0; k < 3; k++) {
    if (!lead_zeros && k < 2 && d[0] == 0 && (k == 0 || d[1] == 0)) continue;
    for (int b = 0; b < 7; b++) {
      if (DIGIT[d[k]] & (1 << b)) lit[base + k * 7 + b] = true;
    }
  }
}

void litState(const Fener &game, bool *lit, int64_t now)
{
  using namespace fener_seg;
  const Ph ph = game.phase();
  const int64_t t = now - game.phaseMs();
  if (ph == Ph::Over && t < Fener::OVER_BLINK_MS && (t / 200) % 2 == 0) {  // all segments blink 3 times
    for (int i = 0; i < SEG_COUNT; i++) lit[i] = true;
    return;
  }
  if (ph == Ph::Title) {  // attract: Game A and B take turns showing their hi-score, the beacon and the sea keep moving
    int g = (now / 1500) & 1;
    int beat = (now / 600) & 1;
    lit[g ? GAME_B : GAME_A] = true;
    litDigits(lit, HI_D0_A, game.hi(g) % Fener::WRAP, false);
    lit[beat ? BEACON_B : BEACON_A] = true;
    for (int l = 0; l < Fener::LANES; l++) lit[WAVE_L0_A + l * 2 + beat] = true;
    return;
  }
  bool blink = ((now / 160) & 1) != 0;
  int wave = game.wavePhase() & 1;
  lit[game.game() ? GAME_B : GAME_A] = !(ph == Ph::Pause && ((now / 250) & 1));
  lit[wave ? BEACON_B : BEACON_A] = true;
  for (int l = 0; l < Fener::LANES; l++) {
    bool kp = game.keeper() == l;
    lit[KEEPER_L0 + l] = lit[LAMP_L0 + l] = lit[BEAM_L0 + l] = kp;
    lit[WAVE_L0_A + l * 2 + wave] = true;
    lit[SAVED_L0 + l] = game.turned(l);
    lit[WRECK_L0 + l] = game.wreck(l) && (ph != Ph::Crash || blink);
  }
  for (int i = 0; i < game.ships(); i++) {
    const Fener::Ship &s = game.ship(i);
    if (s.pos >= 1 && s.pos <= Fener::POSITIONS) lit[SHIP_L0_P1 + s.lane * Fener::POSITIONS + s.pos - 1] = true;
  }
  // hi-score: the digits blink while a new one stands; score: blinks while the double points last
  bool new_hi = game.newHi() && ph == Ph::Over;
  if (!(new_hi && ((now / 250) & 1))) litDigits(lit, HI_D0_A, (new_hi ? game.score() : game.hi(game.game())) % Fener::WRAP, false);
  if (!(game.bonusLeft() > 0 && ph == Ph::Run && ((now / 250) & 1))) litDigits(lit, SCORE_D0_A, game.score() % Fener::WRAP, true);
  for (int i = 0; i < Fener::MAX_MISS; i++) lit[MISS_1 + i] = i < game.misses();
}

}  // namespace

void fenerView(const Fener &game, int64_t now_ms, FenerView &v)
{
  v.segs = fener_seg::SEG_COUNT;
  litState(game, v.lit, now_ms);
  if (game.phase() == Ph::Title) {
    v.card = FenerView::Card::Title;
    v.game[0] = "GAME A";
    v.game[1] = "GAME B";
    v.seas[0] = T("CALM SEAS");
    v.seas[1] = T("BUSY SEAS");
    v.click = game.click() ? T("CLICK ON") : T("CLICK OFF");
  } else if (game.phase() == Ph::Pause) {
    v.card = FenerView::Card::Pause;
    v.pause = T("PAUSE");
    v.resume = T("TAP: CONTINUE");
    v.leave = T("SWIPE SIDEWAYS: MENU");
  }
}

// ---------------------------------------------------------------------------------------------------------------------
// Blackjack ("21"): the table, the totals, the score pips, the buttons and the dealer's lines (translated here)
// ---------------------------------------------------------------------------------------------------------------------

namespace {

using app::games::Blackjack;
using Out = Blackjack::Outcome;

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

static_assert((int)Blackjack::Pose::Count == BlackjackView::POSES, "the view names every pose");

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

void cards(const Blackjack::Hand &h, bool hole_down, BlackjackView::Card *out, int64_t now)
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

void blackjackViewOf(Blackjack &game, BlackjackView &v, int64_t now)
{
  using V = BlackjackView;
  Blackjack::Phase ph = game.phase();
  using Ph = Blackjack::Phase;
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

}  // namespace

void blackjackView(Blackjack &game, int64_t now_ms, BlackjackView &v) { blackjackViewOf(game, v, now_ms); }

// ---------------------------------------------------------------------------------------------------------------------
// The endless runner: the texts over the world, and the world as its picture draws it
// ---------------------------------------------------------------------------------------------------------------------

namespace {

const char *zoneName(int z)
{
  switch (z) {
    case 1: return T("DESERT");
    case 2: return T("CITY");
    case 3: return T("SNOW");
    default: return T("MEADOW");
  }
}

}  // namespace

void runnerView(const app::games::Runner &game, int64_t now, bool world_moved, RunnerView &v)
{
  using Ph = app::games::Runner::Phase;
  using runner::Sim;
  char b[32];
  snprintf(b, sizeof(b), "%05lu", (unsigned long)game.score());
  v.score = b;
  snprintf(b, sizeof(b), "%s %05lu", T("HI"), (unsigned long)game.hi());
  v.hi = b;
  if (game.zoneBanner(now)) v.zone = zoneName(Sim::zoneOf(game.sim().score()));
  if (game.phase() == Ph::Ready) {
    v.panel = RunnerView::Panel::Ready;
    v.title = T("TAP TO RUN");
    v.line1 = T("TOP: JUMP  HOLD: HIGHER");
    v.line2 = T("BOTTOM: DUCK  HOLD: LOW");
  } else if (game.phase() == Ph::Dead) {
    v.panel = RunnerView::Panel::Dead;
    v.title = T("GAME OVER");
    snprintf(b, sizeof(b), "%s %lu", game.newHi() ? T("NEW BEST") : T("SCORE"), (unsigned long)game.score());
    v.line1 = b;
    if (game.retryOpen(now)) v.line2 = T("TAP TO RETRY");
  }
  v.world_moved = world_moved;
}

#define SAME_TYPE(t) static_assert((int)RunnerWorld::t == (int)runner::t, "RunnerWorld mirrors runner::" #t);
SAME_TYPE(PUDDLE) SAME_TYPE(CRATE) SAME_TYPE(TALL) SAME_TYPE(BIRD) SAME_TYPE(BUG) SAME_TYPE(ARCHER) SAME_TYPE(BEAM)
SAME_TYPE(SWARM) SAME_TYPE(PIT) SAME_TYPE(HOPPER) SAME_TYPE(WASP) SAME_TYPE(LEDGE) SAME_TYPE(ARROW) SAME_TYPE(TYPES)
#undef SAME_TYPE
static_assert(RunnerWorld::MAX_OBS == runner::MAX_OBS, "RunnerWorld holds every obstacle");

void runnerWorld(const app::games::Runner &game, RunnerWorld &w)
{
  using Ph = app::games::Runner::Phase;
  using runner::Sim;
  const Sim &sim = game.sim();
  for (int i = 0; i < RunnerWorld::MAX_OBS; i++) {
    const runner::Ob &o = sim.obs[i];
    RunnerWorld::Ob &d = w.obs[i];
    d.x = o.x;
    d.w = o.w;
    d.y = o.y;
    d.t = o.t;
    d.type = o.type;
    d.var = o.var;
    d.alive = o.alive;
    d.active = o.active;
    d.fired = o.fired;
  }
  w.zone = Sim::zoneOf(sim.score());
  w.dist = sim.dist;
  w.view = sim.view;
  w.y = sim.y;
  w.on_ground = sim.on_ground;
  w.ducking = sim.ducking;
  w.ready = game.phase() == Ph::Ready;
  w.dead = game.phase() == Ph::Dead;
  w.ledge_ht = runner::DIMS[runner::LEDGE].ht;
  w.beam_hb = runner::DIMS[runner::BEAM].hb;
  w.run_x0 = runner::RUN_X0;
  w.wasp_y = &Sim::waspY;
}

// ---------------------------------------------------------------------------------------------------------------------
// The tools of the Tools page
// ---------------------------------------------------------------------------------------------------------------------

void levelView(const app::Level &level, const app::Tilt &raw, int64_t now, ToolView &v)
{
  v.kind = ToolView::Kind::Level;
  app::Tilt t = level.relative(raw);
  auto &l = v.level;
  l.ax = t.ax;
  l.ay = t.ay;
  l.level = app::Level::isLevel(t);
  l.title = T("SPIRIT LEVEL");
  l.note_hot = level.note(now);
  l.note = l.note_hot ? (level.noteCleared() ? T("ZERO CLEARED") : T("ZERO SET")) : l.level ? TCTX("readout", "LEVEL") : "";
  l.axes = t.flat ? "X / Y" : "X / Z";
}

void coinView(const app::Coin &coin, int64_t now, ToolView &v)
{
  v.kind = ToolView::Kind::Coin;
  auto &c = v.coin;
  app::Coin::Pose p = coin.pose(now);
  c.c = p.c;
  c.hop = p.hop;
  c.face = p.face;
  c.flipping = coin.flipping();
  c.last = coin.lastFace();
  c.letter = p.face ? T("T") : T("H");
  c.word = c.last < 0 ? T("TAP TO FLIP") : c.last ? T("TAILS") : T("HEADS");
  c.hint = c.last < 0 ? T("OR SHAKE IT") : "";
  char buf[40];
  snprintf(buf, sizeof(buf), "%s %u", T("HEADS"), coin.count(0));
  c.heads = buf;
  snprintf(buf, sizeof(buf), "%s %u", T("TAILS"), coin.count(1));
  c.tails = buf;
}

void breatheView(const app::Breathe &breathe, ToolView &v)
{
  static const char *const PHASES[4] = { N_("BREATHE IN"), N_("HOLD"), N_("BREATHE OUT"), N_("HOLD") };
  v.kind = ToolView::Kind::Breathe;
  auto &b = v.breathe;
  b.size = breathe.size(36, 132);
  b.phase = breathe.phase();
  b.fresh = breathe.fresh();
  b.running = breathe.running();
  b.beep = breathe.beep();
  b.head = b.fresh ? T("TAP TO START") : T(PHASES[b.phase]);
  b.sub = T("BOX BREATHING 4-4-4-4");
  b.seconds = std::to_string(breathe.secondsLeft());
  b.paused = b.running ? "" : TCTX("breathe", "PAUSED");
  char buf[24];
  snprintf(buf, sizeof(buf), "%s %d", T("CYCLES"), breathe.cycles());
  b.cycles = buf;
  b.beep_line = b.beep ? T("BEEP ON") : T("BEEP OFF");
}

void scoreView(const app::Score &score, int64_t now, ToolView &v)
{
  v.kind = ToolView::Kind::Score;
  auto &s = v.score;
  s.left = score.points(0);
  s.right = score.points(1);
  s.armed = score.armed(now);
  s.key = s.armed ? T("AGAIN?") : T("RESET");
}

void lampView(const app::Lamp &lamp, int64_t now, ToolView &v)
{
  static const char *const LAMP_NAMES[] = { N_("WARM WHITE"), N_("COOL WHITE"), N_("AMBER"), N_("RED"), N_("GREEN"), N_("BLUE"), N_("RAINBOW") };
  static_assert(sizeof(LAMP_NAMES) / sizeof(LAMP_NAMES[0]) == 7, "a name per lamp color");
  v.kind = ToolView::Kind::Lamp;
  auto &l = v.lamp;
  l.rgb = lamp.rgb(now);
  l.name_shown = lamp.nameShown(now);
  l.dark_ink = lamp.darkInk();
  l.name = T(LAMP_NAMES[lamp.index()]);
}


// ---------------------------------------------------------------------------------------------------------------------
// Clock, timer, weather (batch 3a)
// ---------------------------------------------------------------------------------------------------------------------

namespace {

std::string two(int v)
{
  char b[4];
  snprintf(b, sizeof(b), "%02d", v);
  return b;
}

bool blinkOn(int64_t now_ms, uint32_t period = 500) { return (now_ms / period) % 2 == 0; }

const char *weekdayName(int d, bool long_name = false)
{
  d = std::clamp(d, 0, 6);
  return long_name ? Lang().weekday_long[d] : Lang().weekday_short[d];
}
const char *monthName(int m) { return Lang().month_upper[std::clamp(m, 1, 12) - 1]; }

const char *const COUNT_LABELS[] = { N_("-1 MIN"), N_("+1 MIN"), N_("+5 MIN"), N_("+10 MIN"), "RESET" };
const char *countLabel(int i) { return i == 4 ? TCTX("count", "RESET") : T(COUNT_LABELS[i]); }

}  // namespace

std::string hhmm(int hour, int minute, bool h24)
{
  int h = hour;
  if (!h24) h = h % 12 == 0 ? 12 : h % 12;
  return two(h) + ":" + two(minute);
}

std::string mss(int32_t secs)
{
  if (secs < 0) secs = 0;
  char b[12];
  snprintf(b, sizeof(b), "%d:%02d", (int)(secs / 60), (int)(secs % 60));
  return b;
}

void clockView(const ClockIn &in, const app::Alarm &alarm, int64_t now_ms, ClockView &v)
{
  v.time = hhmm(in.hour, in.minute, in.h24);
  v.second = in.second;
  v.h24 = in.h24;
  v.period = v.h24 ? "24H" : in.hour < 12 ? "AM" : "PM";
  v.weekday = weekdayName(in.weekday);
  v.weekday_long = weekdayName(in.weekday, true);
  v.date = std::to_string(in.day) + " " + monthName(in.month);
  v.date_line = v.weekday + " " + v.date;
  v.ringing = alarm.ringing();
  v.alarm_on = alarm.on;
  v.alarm_lit = alarm.on && (!v.ringing || blinkOn(now_ms, 300));
  v.alarm_time = two(alarm.hour) + ":" + two(alarm.minute);
  v.alarm_label = v.ringing ? T("WAKE UP!") : "ALARM";
  v.cursor = in.second % 2 == 0;
  v.battery = in.battery;
  v.charging = in.charging;
  v.update = in.update;
  v.new_label = T("NEW");
  v.update_line = std::string(T("NEW ")) + v.update;
  v.batt_label = T("BATT ");
}

void timerView(const app::EggTimer &timer, int32_t left_ms, int64_t now_ms, TimerView &v)
{
  using S = TimerView::State;
  using Phase = app::EggTimer::Phase;
  Phase ph = timer.phase();
  bool done = ph == Phase::Done;
  v.state = ph == Phase::Running ? S::Running : ph == Phase::Paused ? S::Paused : done ? S::Done : S::Idle;
  int32_t left_s = (left_ms + 999) / 1000;
  v.digits = mss(left_s);
  if (v.digits.length() < 5) v.digits = " " + v.digits;
  v.digits_lit = ph != Phase::Paused || blinkOn(now_ms, 400);
  if (done && !blinkOn(now_ms, 300)) v.digits_lit = false;
  v.state_lit = !done || blinkOn(now_ms, 300);
  v.title = T("TIMER");
  v.setting = std::string(T("SET ")) + mss(timer.setS());
  v.armed = timer.setS() > 0;
  v.state_line = ph == Phase::Running ? T("RUNNING") : ph == Phase::Paused ? T("PAUSED") :
                 done ? T("TIME'S UP!") : v.armed ? T("TAP: START") : T("PICK A TIME");
  int32_t total = std::max<int32_t>(1, timer.setS() * 1000);
  v.progress = ph == Phase::Idle ? 0 : done ? 1000 : std::clamp((int)(1000 * (1 - (float)left_ms / total)), 0, 1000);
  for (int i = 0; i < 5; i++) v.buttons[i] = countLabel(i);
}

void weatherView(const WeatherNow &w, ::Sky s, bool day, bool fahrenheit, WeatherView &v)
{
  v.valid = w.valid;
  char t[8];
  if (w.valid) snprintf(t, sizeof(t), "%2d", w.temp);
  else strcpy(t, "--");
  v.temp = t;
  v.sky = (Sky)s;
  v.day = day;
  v.condition = s != ::Sky::Unknown ? Weather_SkyName(s) : T("WAIT");
  std::string hum = Percent(w.humidity);
  v.hum_line = std::string(T("HUM ")) + hum;
  v.wind_line = std::string(T("WIND ")) + std::to_string(w.wind);
  v.compact_line = hum + "  " + std::to_string(w.wind) + (fahrenheit ? " MPH" : T(" KM/H"));
  for (int i = 0; i < 3; i++) {
    const WeatherDay &d = w.next[i];
    v.days[i].shown = d.weekday >= 0;
    if (!v.days[i].shown) continue;
    v.days[i].sky = (Sky)d.sky;
    v.days[i].name = weekdayName(d.weekday);
    v.days[i].t_max = std::to_string(d.t_max);
    v.days[i].t_min = std::to_string(d.t_min);
    v.days[i].rain = d.rain >= 0 ? std::string(T("RAIN ")) + Percent(d.rain) : std::string();
    v.days[i].rain_hot = d.rain >= 50;
  }
}


void radioView(const RadioIn &in, int64_t now_ms, RadioView &v)
{
  using P = RadioIn::Play;
  v.channel = "CH " + two(in.station + 1);
  v.genre = in.group_name;
  str::upper(v.genre);
  v.station = in.station_name;
  v.time = in.time;
  v.playing = in.play == P::Playing;
  v.failed = in.play == P::Failed;
  v.station_index = in.station;
  v.station_count = in.station_count;
  v.group = in.group;
  v.groups = in.groups;
  for (int i = 0; i < v.groups; i++) {
    v.genres[i] = in.group_keys[i];
    str::upper(v.genres[i]);
  }
  v.volume = in.volume;
  v.volume_label = T("VOL");
  // under the name: what is playing; the machines' 16 px cells take the shorter wording (20 fit beside the companion)
  std::string dots = str::sub(std::string("..."), 0, (int)(now_ms / 400 % 4));
  switch (in.play) {
    case P::Off:
      v.line = T("STOPPED · TAP TO PLAY");
      v.line_narrow = T("STOPPED: TAP TO PLAY");
      break;
    case P::Connecting: v.line = v.line_narrow = std::string(T("CONNECTING")) + dots; break;
    case P::Failed:
      v.line = T("NO SIGNAL · TAP TO RETRY");
      v.line_narrow = T("NO SIGNAL: TAP AGAIN");
      break;
    case P::Playing:
      v.line = in.title;
      if (!v.line.length()) v.line = T("LIVE");
      v.line_narrow = v.line;
      break;
  }
}

}  // namespace model
