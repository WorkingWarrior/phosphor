#ifdef BOARD_TOUCH349

#include "fishtank.h"
#include <esp_random.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <algorithm>
#include <esp_timer.h>
#include <time.h>
#include "px.h"
#include "retro_scene.h"
#include "surface.h"
#include "look.h"
#include "host.h"

using namespace px;

static constexpr float LEVEL = 10;  // surface row with the board upright
static constexpr int SAND = 74;     // top of the sand, roughly

// Fish sprites, facing right; the tail is on the left.
static const char *const CLOWN[] = { "....kook....", "k..oowoowoo.", "koooowoowoeo", "koooowoowooo", "k..oowoowoo.",
                                     "....kook...." };
static const char *const TANG[] = { ".....dddd.....", "y...dbbbbbd...", "yy.dbbddbbbbd.", "yyybbbbbddbbeb",
                                    "yyybbbbbbbbbbb", "yy.dbbbbbbbbd.", "y...dbbbbbd...", ".....dddd....." };
static const char *const TETRA[] = { ".ssssss.", "scccccce", ".rrrsss." };
static const char *const ANGEL[] = { "..s........", "..ss.......", "..sss......", "...sgss....", "...sgssss..",
                                     "s..sgssgsse", "ssssgssgsss", "s..sgssgss.", "...sgssss..", "...sgss....",
                                     "..sss......", "..ss.......", "..s........" };
static const char *const GOLD[] = { "......aa....", "AA..aaaaaa..", ".AAaaaaaaaea", "..Aaaaaaaaaa", ".AAaaaaaaaa.",
                                    "AA..aaaaa...", "......a....." };
static const char *const GRAMMA[] = { "...yyppp..", "y.yyypppp.", "yyyyypppep", "y.yyypppp.", "...yyppp.." };
// The big one: a slow humphead wrasse.
static const char *const BIG[] = { "..............GGGG......", "...........GGGGGGGGG....", "G........GGGHGGGGGGGGG..", "GG.....GGGGGHGGHGGGGGGG.", "GGG..GGGHGGGGGGGHGGGGeGG", "GGGGGGGGGGHGGGGGGGGGGGGG", "GGGGGGGHGGGGHGGGGGGGGGkk", "GGG..GGGGGGGGGGGHGGGGGG.", "GG.....vGGGGGGGGGGGGGG..", "G.......vvGGGGGGGGGG....", "...........vvvGGGv......", ".............vv........." };
static const char *const FISH_KEY = "owkebdyscrgaApGHv";
static const uint8_t FISH_VALS[] = { O1, N6, N1, N1, U1, U2, Y1, N5, C3, R3, N3, F4, F3, P1, G2, G3, W4 };

struct Kind {
  const char *const *rows;
  uint8_t n, w, tail;
  float speed;
};
enum { K_CLOWN, K_TANG, K_TETRA, K_ANGEL, K_GOLD, K_GRAMMA, K_BIG };
static const Kind KINDS[] = { { CLOWN, 6, 12, 3, 0.45f },  { TANG, 8, 14, 3, 0.55f }, { TETRA, 3, 8, 2, 0.75f },
                              { ANGEL, 13, 11, 3, 0.25f }, { GOLD, 7, 12, 4, 0.35f }, { GRAMMA, 5, 10, 2, 0.42f },
                              { BIG, 12, 24, 4, 0.18f } };

// The 2600 tank is 8x4 blocks (RetroScene_Block() == 4 Px): a fish is a few flat blocks of one color, one block per
// character, with its tail in the first column(s). w, n and tail are in Px, like KINDS, for the swimming.
static const char *const A_CLOWN[] = { ".oo", "ooo" };
static const char *const A_TANG[] = { "b.bb", "bbbb" };
static const char *const A_TETRA[] = { "ccc" };
static const char *const A_ANGEL[] = { ".s.", "sss", ".s." };
static const char *const A_GOLD[] = { "aaa", ".aa" };
static const char *const A_GRAMMA[] = { "ppp" };
static const char *const A_BIG[] = { "..GG.", "GGGGG", "..GG." };
static const Kind A_KINDS[] = { { A_CLOWN, 4, 12, 4, 0.45f },  { A_TANG, 4, 16, 4, 0.55f }, { A_TETRA, 2, 12, 4, 0.75f },
                                { A_ANGEL, 6, 12, 4, 0.25f }, { A_GOLD, 4, 12, 4, 0.35f }, { A_GRAMMA, 2, 12, 4, 0.42f },
                                { A_BIG, 6, 20, 8, 0.18f } };
static int blk = 1;  // Px per machine pixel of the picture under the fish

struct Fish {
  uint8_t kind;
  float x, y, ty;
  int dir;  // +1 right, -1 left
  uint16_t retarget;
  float home;  // x it likes to stay near (clownfish: the anemone), < 0 = anywhere
};
static const Kind &kindOf(const Fish &f) { return (blk >= 4 ? A_KINDS : KINDS)[f.kind]; }

static Fish fish[] = {
  { K_CLOWN, 70, 52, 52, 1, 40, 82 },  { K_CLOWN, 96, 58, 58, -1, 90, 82 }, { K_TANG, 200, 30, 30, -1, 60, -1 },
  { K_ANGEL, 150, 24, 24, 1, 120, -1 }, { K_GOLD, 250, 44, 44, -1, 70, -1 }, { K_GRAMMA, 40, 36, 36, 1, 50, -1 },
  { K_TETRA, 120, 38, 38, 1, 30, -1 }, { K_TETRA, 110, 34, 34, 1, 0, -1 },   { K_TETRA, 108, 42, 42, 1, 0, -1 },
  { K_TETRA, 98, 38, 38, 1, 0, -1 },    { K_TETRA, 124, 44, 44, 1, 0, -1 },   { K_TETRA, 102, 31, 31, 1, 0, -1 },
  { K_TETRA, 114, 47, 47, 1, 0, -1 },  // followers start in formation (see SCHOOL_DX/DY)
  { K_BIG, 200, 44, 44, -1, 120, -1 },
};
static constexpr int FISH_COUNT = sizeof(fish) / sizeof(fish[0]);
static constexpr int SCHOOL_LEAD = 6;  // the tetras after it follow it at these offsets
static const int8_t SCHOOL_DX[] = { 0, 10, 12, 22, -4, 18, 6 }, SCHOOL_DY[] = { 0, -4, 4, 0, 6, -7, 9 };

struct Dot {
  float x, y;
  uint16_t life;  // frames left, 0 = unused
};
static Dot bubbles[16];
static Dot food[9];
static uint32_t frame_no = 0;
static float slope = 0, slope_v = 0, chop = 0;
static int64_t panic_until = 0;

static float frand() { return (esp_random() & 0xffff) / 65535.0f; }
static uint32_t hash32(uint32_t v)
{
  v ^= v >> 16;
  v *= 0x7feb352d;
  v ^= v >> 15;
  v *= 0x846ca68b;
  return v ^ (v >> 16);
}

// ---- night (hold) and the rare daily visitor ------------------------------------------------------------------------
static bool night = false;
static uint8_t dark[COLORS];

static void initDark()
{
  for (int i = 0; i < COLORS; i++) dark[i] = i;
  dark[W5] = W3, dark[W4] = W2, dark[W3] = W1, dark[W2] = W1, dark[W1] = NIGHT;
  dark[S3] = S1, dark[S2] = S1, dark[S1] = D1;
  dark[G3] = G2, dark[G2] = G1;
  dark[N5] = N4, dark[N4] = N3, dark[N3] = N2, dark[N2] = N1;
  dark[M2] = M1;
}
static inline uint8_t dk(uint8_t c) { return night ? dark[c] : c; }

void Fishtank_Hold()
{
  night = !night;
  if (night) initDark();
}

// A turtle or a seahorse swims through once a day, at a random time while the page is on.
static const char *const TURTLE[2][7] = {
  { ".....oooooooo.....", "...ooDdDdDdDdoo...", "..oDdDdDdDdDdDo...", ".oDdDdDdDdDdDdosss", "fooooooooooooosses", "..fff.......ffs...", ".ff...........f..." },
  { ".....oooooooo.....", "...ooDdDdDdDdoo...", "..oDdDdDdDdDdDo...", ".oDdDdDdDdDdDdosss", "fooooooooooooosses", "...ff.......sff...", "..f..........ff..." },
};
static const uint8_t TURTLE_C[] = { D1, D2, D3, G3, G2, N1 };
static const char *const HORSE[2][14] = {
  { "..yyy...", ".yyeyyyy", ".yyyy...", "..yy....", "..yyy...", "..yyay..", "..yya...", "..yy....", "...yy...", "...yy...", "..yy....", "..yyyy..", "...yyy..", "..yy.yy." },
  { "..yyy...", ".yyeyyyy", ".yyyy...", "..yy....", "..yyy...", "..yyyy..", "..yya...", "..yy....", "...yy...", "...yy...", "..yy....", "..yyyy..", "...yyy..", "..yy.yy." },
};
static const uint8_t HORSE_C[] = { O1, F4, N1 };
// 2600 tank: one block per character
static const char *const A_TURTLE[] = { ".ddd...", "dddddss", ".f..f.." };
static const char *const A_HORSE[] = { ".yy", "yy.", ".y.", "yy." };

static int visit_day = -1;      // day the visitor last came
static int32_t visit_wait = 0;  // frames of watching until the next one
static int visit_kind = -1;     // 0 turtle, 1 seahorse, -1 none swimming
static float visit_x, visit_y;
static int visit_dir;

static int dayId()
{
  time_t t = time(nullptr);
  if (t < 100000) return -1;  // no clock yet
  struct tm lt;
  localtime_r(&t, &lt);
  return (lt.tm_year % 100) * 400 + lt.tm_yday;
}

static void visitorStep()
{
  if (visit_kind < 0) {
    int d = dayId();
    if (d < 0 || d == visit_day) return;
    if (!visit_wait) visit_wait = 1200 + esp_random() % 9000;  // 1 to 10 minutes
    if (--visit_wait > 0) return;
    visit_wait = 0;
    visit_day = d;
    visit_kind = esp_random() & 1;
    visit_dir = esp_random() & 1 ? 1 : -1;
    visit_x = visit_dir > 0 ? -22 : W + 4;
    visit_y = visit_kind ? 30 + esp_random() % 10 : 26 + esp_random() % 20;
    return;
  }
  visit_x += visit_dir * (visit_kind ? 0.22f : 0.33f);
  if (visit_x < -24 || visit_x > W + 6) visit_kind = -1;
}

static void visitorDraw()
{
  if (visit_kind < 0) return;
  int f = (frame_no / (visit_kind ? 6 : 9)) % 2;
  int x = lroundf(visit_x), y = lroundf(visit_y + sinf(frame_no * 0.05f) * (visit_kind ? 2.0f : 1.0f));
  bool flip = visit_dir < 0;
  if (blk >= 4) {  // blocks on the machine's grid
    const char *const *rows = visit_kind ? A_HORSE : A_TURTLE;
    int n = visit_kind ? 4 : 3, cols = strlen(rows[0]);
    for (int j = 0; j < n; j++)
      for (int i = 0; i < cols; i++) {
        char ch = rows[j][i];
        if (ch == '.') continue;
        uint8_t c = ch == 'd' ? D2 : ch == 's' || ch == 'f' ? G3 : O1;
        set((x & ~3) + 4 * (flip ? cols - 1 - i : i), (y & ~1) + 2 * j, c);
      }
    return;
  }
  if (visit_kind) sprite(HORSE[f], 14, x, y, "yae", HORSE_C, flip);
  else sprite(TURTLE[f], 7, x, y, "odDsfe", TURTLE_C, flip);
}

static float surfaceAt(float x)
{
  float t = frame_no * 0.05f;
  return LEVEL + slope * (x - W / 2) + chop * sinf(x * 0.09f + t * 5) + 0.35f * sinf(x * 0.05f - t * 1.1f);
}

static float sandAt(int x) { return SAND + 2 * sinf(x * 0.045f) + sinf(x * 0.13f + 1); }

static void updateWater()
{
  const float dt = 0.05f;
  float gx = 0, gy = 1, gz = 0;
  if (scenes::host().motion_ok()) scenes::host().gravity(gx, gy, gz);
  float target = std::clamp(-gx / std::max(0.3f, gy), -0.1f, 0.1f);  // calm: the surface leans, it does not slosh much
  slope_v += ((target - slope) * 18 - slope_v * 4.5f) * dt;
  slope += slope_v * dt;
  float shake = scenes::host().motion_ok() ? scenes::host().shake() : 0;
  chop = std::min(1.4f, std::max(chop * expf(-dt / 0.8f), shake * 1.2f));
  bool knock = scenes::host().motion_ok() && scenes::host().take_knock();
  if (shake > 0.3f || knock) {
    panic_until = (esp_timer_get_time() / 1000) + 2200;
  }
}

static int nearestFood(const Fish &f)
{
  int best = -1;
  float best_d = 1e9;
  for (int i = 0; i < 9; i++) {
    if (!food[i].life) continue;
    float d = fabsf(food[i].x - f.x) + fabsf(food[i].y - f.y);
    if (d < best_d) {
      best_d = d;
      best = i;
    }
  }
  return best;
}

static void swim(Fish &f, int idx)
{
  const Kind &k = kindOf(f);
  float max_y = sandAt((int)f.x + k.w / 2) - k.n - 1;
  float min_y = std::min(max_y, surfaceAt(f.x + k.w / 2) + 2);
  bool panic = (esp_timer_get_time() / 1000) < panic_until;
  if (f.kind == K_TETRA && idx != SCHOOL_LEAD) {
    const Fish &lead = fish[SCHOOL_LEAD];
    int o = idx - SCHOOL_LEAD;
    float tx = lead.x - lead.dir * SCHOOL_DX[o], ty = lead.y + SCHOOL_DY[o];
    if (panic) {  // the school bursts apart, then gathers again
      tx += sinf(idx * 2.1f + frame_no * 0.25f) * 30;
      ty += cosf(idx * 1.7f + frame_no * 0.2f) * 12;
    }
    float sp = panic ? 2.4f : 0.9f;
    f.x += std::clamp(tx - f.x, -sp, sp);
    f.y += std::clamp(ty - f.y, -sp * 0.5f, sp * 0.5f);
    f.y = std::clamp(f.y, min_y, max_y);
    if (fabsf(tx - f.x) > 1.5f) f.dir = tx > f.x ? 1 : -1;
    return;
  }
  int target = f.kind == K_TETRA ? -1 : nearestFood(f);
  if (panic) {  // startled: dashes, turns at random
    if (f.retarget-- == 0 || f.retarget > 40) {
      f.retarget = 6 + esp_random() % 18;
      f.dir = esp_random() & 1 ? 1 : -1;
      f.ty = min_y + frand() * std::max(0.0f, max_y - min_y);
    }
    f.x += f.dir * k.speed * 3.6f;
    f.y += std::clamp(f.ty - f.y, -0.9f, 0.9f);
  } else if (target >= 0) {
    Dot &p = food[target];
    float mouth = f.x + (f.dir > 0 ? k.w - 1 : 0);
    if (fabsf(p.x - mouth) > 1.5f) f.dir = p.x > mouth ? 1 : -1;
    f.ty = std::clamp(p.y - k.n / 2.0f, min_y, max_y);
    if (fabsf(p.x - mouth) < 2 && fabsf(p.y - (f.y + k.n / 2.0f)) < 2.5f) p.life = 0;  // eaten
    f.x += f.dir * k.speed * 1.7f;
    f.y += std::clamp(f.ty - f.y, -0.4f, 0.4f);
  } else {
    f.x += f.dir * k.speed * (night ? 0.6f : 1.0f);
    if (f.retarget-- == 0) {
      f.retarget = 50 + esp_random() % 160;
      f.ty = min_y + 2 + frand() * std::max(0.0f, max_y - min_y - 4);
      if (f.home >= 0) {  // clownfish keep close to the anemone
        f.ty = std::clamp(46 + frand() * 14, min_y, max_y);
        f.dir = f.x < f.home ? 1 : -1;
        f.retarget = 30 + esp_random() % 60;
      } else if (frand() < 0.3f) {
        f.dir = -f.dir;
      }
    }
    f.y += std::clamp(f.ty - f.y, -0.15f, 0.15f);
    f.y += sinf((frame_no + idx * 37) * 0.07f) * 0.05f;
  }
  if (f.x < 2) {
    f.x = 2;
    f.dir = 1;
  } else if (f.x > W - k.w - 2) {
    f.x = W - k.w - 2;
    f.dir = -1;
  }
  f.y = std::clamp(f.y, min_y, max_y);
}

// A fish with its tail beating (the tail columns move up and down).
static void drawFish(const Fish &f, int idx)
{
  const Kind &k = kindOf(f);
  bool flip = f.dir < 0;
  bool panic = (esp_timer_get_time() / 1000) < panic_until;
  float beat = sinf(frame_no * (panic ? 1.1f : 0.45f) + idx * 1.3f);
  int x0 = lroundf(f.x), y0 = lroundf(f.y);
  if (blk >= 4) {  // blocks on the grid; the tail flicks a block up or down
    int cols = k.w / 4, rows = k.n / 2, tail = k.tail / 4, bx0 = x0 & ~3, by0 = y0 & ~1;
    int nk = strlen(FISH_KEY);
    for (int j = 0; j < rows; j++)
      for (int i = 0; i < cols; i++) {
        const char *p = (const char *)memchr(FISH_KEY, k.rows[j][i], nk);
        if (!p) continue;
        int dy = i < tail && fabsf(beat) > 0.5f ? (beat > 0 ? 1 : -1) : 0;
        set(bx0 + 4 * (flip ? cols - 1 - i : i), by0 + 2 * (j + dy), FISH_VALS[p - FISH_KEY]);
      }
    return;
  }
  int nk = strlen(FISH_KEY);
  for (int j = 0; j < k.n; j++) {
    for (int i = 0; i < k.w; i++) {
      const char *p = (const char *)memchr(FISH_KEY, k.rows[j][i], nk);
      if (!p) continue;
      int dy = i < k.tail ? lroundf(beat * (k.tail - i) / (float)k.tail) : 0;
      set(x0 + (flip ? k.w - 1 - i : i), y0 + j + dy, FISH_VALS[p - FISH_KEY]);
    }
  }
}

void Fishtank_Feed(int screen_x)
{
  float x = std::clamp(screen_x / 2, 8, W - 8);
  for (int n = 0, i = 0; i < 9 && n < 3; i++) {
    if (!food[i].life) {
      food[i] = { x + (n - 1) * 3.0f, surfaceAt(x) + 1 + n * 2.0f, 500 };
      n++;
    }
  }
}

static void lighten(int x, int y)
{
  uint8_t c = get(x, y);
  if (c >= W1 && c < W4) set(x, y, c + 1);
}

static void plant(int x, int h, float t, uint8_t dark, uint8_t lit, int seed)
{
  for (int k = 0; k < h; k++) {
    float sway = sinf(k * 0.22f + t + seed) * 2.2f * k / h;
    int y = (int)sandAt(x) - k, xx = x + lroundf(sway);
    set(xx, y, dark);
    set(xx + 1, y, k % 7 < 4 ? lit : dark);
    if (k % 6 == 3) {  // a leaf
      int s = (k / 6) % 2 ? 1 : -1;
      for (int l = 1; l <= 3; l++) set(xx + (s > 0 ? 1 : 0) + s * l, y - l / 2, l == 3 ? lit : dark);
    }
  }
}

static void drawTank(float t)
{
  // water, deep at the bottom; dark air above the surface
  static const uint8_t WATER[] = { W4, W3, W2, W2, W1 };
  gradient(0, H, WATER, 5);
  float surf[W];
  for (int x = 0; x < W; x++) {
    surf[x] = surfaceAt(x);
    int s = lroundf(surf[x]);
    for (int y = 0; y < s && y < H; y++) buf[y][x] = y < 2 ? N2 : N1;
    set(x, s, W5);
    if ((x + frame_no / 3) % 9 < 5) set(x, s + 1, W4);
  }
  // light shafts from the surface, drifting
  for (int r = 0; r < (night ? 0 : 4); r++) {
    float x0 = 40 + r * 78 + sinf(t * 0.3f + r * 2) * 14;
    for (int y = (int)LEVEL + 2; y < SAND; y++) {
      int cx = lroundf(x0 + (y - LEVEL) * 0.45f);
      int w = 7 + r % 3 * 2;
      for (int x = cx; x < cx + w; x++) {
        if (((x + y) & 1) && (y < 50 || ((x * 3 + y) % 4 == 0))) lighten(x, y);
      }
    }
  }
  // far rocks in the haze
  for (int x = 0; x < W; x++) {
    int top = 58 + lroundf(6 * sinf(x * 0.021f + 0.5f) + 3 * sinf(x * 0.067f));
    for (int y = top; y < SAND + 2; y++) set(x, y, W1);
  }
  // sand with grain and moving caustics
  for (int x = 0; x < W; x++) {
    int top = (int)sandAt(x);
    for (int y = top; y < H; y++) {
      uint32_t h = hash32(x * 131 + y * 7919);
      uint8_t c = y == top ? S3 : (h % 11 == 0 ? S1 : (h % 17 == 0 ? S3 : S2));
      float caustic = sinf(x * 0.21f + t * 1.7f) + sinf(x * 0.13f - y * 0.5f + t * 1.1f);
      if (y < top + 4 && caustic > 1.5f) c = S3;
      set(x, y, c);
    }
  }
  // kelp behind, rocks, the anemone, the coral
  plant(18, 52, t, G1, G2, 1);
  plant(26, 40, t * 1.1f, G1, G2, 4);
  plant(232, 58, t * 0.9f, G1, G2, 2);
  plant(300, 46, t, G1, G2, 7);
  auto rock = [](int cx, int r, int h) {
    for (int y = -h; y <= 0; y++) {
      int hw = (int)(r * sqrtf(1 - (float)(y * y) / (h * h)));
      for (int x = -hw; x <= hw; x++) {
        int sy = (int)sandAt(cx) + y + 1;
        uint8_t c = (x < -hw / 2 || y > -2) ? N2 : (x > hw / 3 && y < -h / 2 ? N4 : N3);
        set(cx + x, sy, c);
      }
    }
  };
  rock(170, 16, 9);
  rock(186, 9, 6);
  rock(272, 12, 7);
  // anemone: swaying tentacles with magenta tips
  for (int k = 0; k < 13; k++) {
    int bx = 74 + k * 2, len = 9 + (k * 5) % 6;
    for (int l = 0; l < len; l++) {
      float sway = sinf(t * 1.6f + k * 0.6f + l * 0.25f) * l * 0.25f;
      set(bx + lroundf(sway), (int)sandAt(bx) - 1 - l, l == len - 1 ? M2 : (l > len - 4 ? P1 : N5));
    }
  }
  // coral: a branching magenta fan
  for (int b = 0; b < 6; b++) {
    float a = -1.2f + b * 0.48f;
    int x = 214, y = (int)sandAt(214);
    for (int l = 0; l < 16 - std::abs(b - 2) * 2; l++) {
      x += lroundf(sinf(a + sinf(l * 0.7f + b) * 0.3f) * 1.2f);
      y -= 1;
      set(x, y, l % 5 == 4 ? M2 : M1);
      if (l % 4 == 2) set(x + (b % 2 ? 1 : -1), y, M2);
    }
  }
}

static void drawFront(float t)
{
  // front kelp and grass
  plant(132, 30, t * 1.2f, dk(G2), dk(G3), 3);
  plant(312, 26, t * 1.3f, dk(G2), dk(G3), 5);
  for (int g = 0; g < 14; g++) {
    int x = (g * 53 + 11) % W, hgt = 3 + g % 4;
    for (int l = 0; l < hgt; l++) set(x + lroundf(sinf(t + g) * l * 0.3f), (int)sandAt(x) - l, l == hgt - 1 ? dk(G3) : dk(G2));
  }

}

void Fishtank_Draw(const char *corner_text)
{
  frame_no++;
  float t = frame_no * 0.05f;
  updateWater();

  bool art = RetroScene_Begin(RetroArt::Aquarium);  // the theme's picture of the tank; fish and bubbles on top
  if (!art) {
    drawTank(t);
    if (night)
      for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) buf[y][x] = dark[buf[y][x]];
  }
  blk = art ? RetroScene_Block() : 1;
  // bubbles from the rock, popping at the surface
  if (frame_no % 9 == 0) {
    for (auto &b : bubbles) {
      if (!b.life) {
        b = { 172.0f + frand() * 3, sandAt(172) - 10, 300 };
        break;
      }
    }
  }
  for (auto &b : bubbles) {
    if (!b.life) continue;
    b.y -= 0.55f;
    b.x += sinf(b.y * 0.4f) * 0.25f;
    b.life--;
    if (b.y < surfaceAt(b.x) + 1) {
      b.life = 0;
      continue;
    }
    int x = lroundf(b.x), y = lroundf(b.y);
    if (blk >= 4) {  // one block
      set(x & ~3, y & ~1, W5);
    } else if (b.y < 40) {  // grown on the way up: a ring
      set(x, y - 1, W5);
      set(x - 1, y, W5);
      set(x + 1, y, W5);
      set(x, y + 1, W4);
    } else {
      set(x, y, W5);
    }
  }
  // food: straight down, then lies on the sand for a while
  for (auto &p : food) {
    if (!p.life) continue;
    p.life--;
    if (p.y < sandAt(p.x) - 1) p.y += 0.22f;
    int fx = lroundf(p.x), fy = lroundf(p.y);
    set(blk >= 4 ? fx & ~3 : fx, blk >= 4 ? fy & ~1 : fy, F4);
  }
  for (int i = 0; i < FISH_COUNT; i++) swim(fish[i], i);
  for (int i = 0; i < FISH_COUNT; i++) drawFish(fish[i], i);
  visitorStep();
  visitorDraw();
  if (art) {
    RetroScene_End(corner_text);
    if (night) {  // the machine's picture, half as bright
      uint16_t *c = surface::pixels();
      for (int i = 0; i < surface::W * surface::H; i++) c[i] = (c[i] >> 1) & 0x7BEF;
    }
    return;
  }
  drawFront(t);
  present();
  if (corner_text && *corner_text) {
    px::corner(corner_text, 2, scenes::look().pal.dim);
  }
}

#endif
