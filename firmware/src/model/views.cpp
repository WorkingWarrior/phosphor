#include "views.h"
#include "fener_segments.h"
#include "../app/games/fener.h"
#include "../app/lang/Lang.h"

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

}  // namespace model
