#include "runner_world.h"
#include <math.h>
#include <string.h>
#include <esp_timer.h>
#include "look.h"
#include "px.h"
#include "surface.h"

namespace scenes {

namespace {

using RW = model::RunnerWorld;
using enum model::RunnerWorld::Type;

constexpr int GROUND_Y = 146;  // feet, in pixels
constexpr int RUNNER_SX = 44;  // the runner's left edge, in pixels

// Sprites: '#' main color, 'o' detail color, '.' empty.
const char *const RUN_A[] = { "...####..", "..######.", "..#####o.", "..######.", "...####..", "oo.####..", ".o#####.#", "..#####.#", "..#####..", "..##.##..", ".##...##.", "##.....##" };
const char *const RUN_B[] = { "...####..", "..######.", "..#####o.", "..######.", "...####..", "oo.####..", ".o#####.#", "..#####.#", "..#####..", "...###...", "...#.#...", "..##.##.." };
const char *const RUN_J[] = { "...####..", "..######.", "..#####o.", "..######.", "...####..", "oo.####..", ".o#####.#", "..#####.#", "..#####..", ".#######.", ".##...##.", "........." };
const char *const RUN_D[] = { "...####..", "..#####o.", "oo.####..", "o########", ".#######.", ".##...##." };
const char *const PUDDLE_S[] = { "...########...", ".############." };
const char *const CRATE_S[] = { "########", "#oo..oo#", "#.oooo.#", "#.oooo.#", "#oo..oo#", "########" };
const char *const TALL_S[] = { "########", "#oo..oo#", "#.oooo.#", "#.oooo.#", "#oo..oo#", "########", "########", "#oo..oo#", "#.oooo.#", "#.oooo.#", "#.oooo.#", "#oo..oo#", "########" };
const char *const BIRD_A[] = { "o.........o", "oo.......oo", ".ooo###ooo.", "oo.#o####..", "...#####...", "....#.#...." };
const char *const BIRD_B[] = { "...........", "...#####...", "ooo#o####oo", ".ooo####oo.", "...#####...", "....#.#...." };
const char *const BUG_A[] = { "o......o", ".o####o.", "########", "#.#..#.#" };
const char *const BUG_B[] = { "o......o", ".o####o.", "########", ".#.##.#." };
const char *const HOP_G[] = { "o.o.....", ".#####..", "#o####.#", "########", "##....##" };
const char *const HOP_A[] = { "o.o.....", ".#####..", "#o####.#", "########", "#......#" };
const char *const SWARM_S[] = { "o#o...o#o.o#o.", ".#.....#...#..", "....o#o.......", ".....#........", "o#o.......o#o.", ".#.........#.." };
const char *const WASP_A[] = { "...o.o...", "..ooooo..", "#o#o#o##.", ".#o#o#o#.", "...#.#..." };
const char *const WASP_B[] = { ".........", "...ooo...", "#o#o#o##.", ".#o#o#o#.", "..o#.#o.." };
const char *const ARROW_S[] = { ".#......o#", "##########", ".#......o#" };
const char *const BEAM_S[] = { "##oo##oo##oo##oo##oo##oo##oo##", "##############################", "##############################", "#.#.#.#.#.#.#.#.#.#.#.#.#.#.#." };
const char *const ARCHER_HI_I[] = { "......###....", "..#o.#####...", ".#.o.#o####..", "#..o######...", ".#.o..###....", "..#o.#####...", ".....#####...", ".....#####...", "......##.##..", "......##.##..", ".....###.###.", "....####.####" };
const char *const ARCHER_HI_D[] = { "......###....", "..#o.#####...", ".#..o#o####..", "#oooo#####...", ".#..o.###....", "..#o.#####...", ".....#####...", ".....#####...", "......##.##..", "......##.##..", ".....###.###.", "....####.####" };
const char *const ARCHER_LO_I[] = { "......###....", ".....#####...", ".....#o####..", ".....#####...", "......###....", ".....#####...", ".....#####...", "..#o.#####...", ".#.o..##.##..", "#..o####.##..", ".#.o.###.###.", "..#o####.####" };
const char *const ARCHER_LO_D[] = { "......###....", ".....#####...", ".....#o####..", ".....#####...", "......###....", ".....#####...", ".....#####...", "..#o.#####...", ".#..o.##.##..", "#oooo###.##..", ".#..o###.###.", "..#o####.####" };

struct Spr {
  const char *const *rows;
  int n;
};
#define SPR(a) { a, (int)(sizeof(a) / sizeof(a[0])) }

// A filled disc (flat color, no clipping to its bounding box).
void disc(int cx, int cy, int r, uint16_t color)
{
  for (int dy = -r; dy <= r; dy++) {
    int dx = (int)sqrtf((float)(r * r - dy * dy) + 0.5f);
    ui::fx::canvasFill(surface::canvas(), cx - dx, cy + dy, 2 * dx + 1, 1, color);
  }
}

int sc() { return runnerScale(); }

struct Look {
  uint16_t body, accent, band;  // band: color of every second row (2600), 0 = none
  bool outline;                 // VFD: only the rim is drawn, glowing
  uint16_t halo;
};

// Draws a sprite at pixel (x, y) with its feet/bottom at the given row.
void drawSprite(const char *const *rows, int n, int x, int ybottom, int s, const Look &lk, bool flip = false)
{
  int top = ybottom - n * s;
  for (int pass = lk.outline && look().effects.glow ? 0 : 1; pass < 2; pass++) {
    for (int j = 0; j < n; j++) {
      int len = strlen(rows[j]);
      for (int i = 0; i < len; i++) {
        char c = rows[j][i];
        if (c == '.') continue;
        int ii = flip ? len - 1 - i : i;
        if (lk.outline && c == '#') {  // rim only: a body pixel with an empty neighbour
          bool edge = i == 0 || i == len - 1 || j == 0 || j == n - 1 || rows[j][i - 1] == '.' || rows[j][i + 1] == '.' ||
                      (int)strlen(rows[j - 1]) <= i || rows[j - 1][i] == '.' || (int)strlen(rows[j + 1]) <= i || rows[j + 1][i] == '.';
          if (!edge) continue;
        }
        if (pass == 0) {
          ui::fx::canvasFill(surface::canvas(), x + ii * s - 1, top + j * s - 1, s + 2, s + 2, lk.halo);
        } else {
          uint16_t col = c == 'o' ? lk.accent : (lk.band && (j & 1)) ? lk.band : lk.body;
          ui::fx::canvasFill(surface::canvas(), x + ii * s, top + j * s, s, s, col);
        }
      }
    }
  }
}

void drawSprite(const Spr &sp, int x, int ybottom, int s, const Look &lk, bool flip = false) { drawSprite(sp.rows, sp.n, x, ybottom, s, lk, flip); }

uint16_t rgb12(int r, int g, int b)  // 4 bits per channel, like the Amiga chipset
{
  return px::rgb((r >> 4) * 17, (g >> 4) * 17, (b >> 4) * 17);
}

uint16_t mix(uint16_t a, uint16_t b, int t)  // t 0..255 of b
{
  int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31, br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
  int r = ar + (br - ar) * t / 255, g = ag + (bg - ag) * t / 255, bl = ab + (bb - ab) * t / 255;
  return (r << 11) | (g << 5) | bl;
}

int pmod(int a, int m) { return ((a % m) + m) % m; }

// One scenery zone of one theme: sky, backdrop colors, ground. The zone changes every 400 m.
struct Scene {
  uint16_t sky, sky2;                // flat: sky; gradient and bands: the two ends / the two band colors
  uint16_t sun;                      // 0 = none
  uint16_t far_c, near_c, win;       // far props, near props, windows / snow / flowers
  uint16_t g_top, g_body, g_dot;     // ground: top stripe, body, specks
  uint16_t hole;                     // what shows through a pit
};
Scene scene_now;


Scene sceneFor(int z)
{
  using px::rgb;
  Scene s = {};
  switch (look().id) {
    case C64:  // flat sky, the 16 colors of the machine
      switch (z) {
        case 0: s = { look().pal.bg, look().pal.bg, 0, rgb(108, 94, 181), 0xFFFF, 0xFFFF, rgb(88, 141, 67), rgb(111, 79, 37), rgb(67, 57, 0), 0 }; break;
        case 1: s = { rgb(112, 164, 178), 0, rgb(184, 199, 111), rgb(184, 105, 98), rgb(88, 141, 67), 0xFFFF, rgb(184, 199, 111), rgb(111, 79, 37), rgb(67, 57, 0), 0 }; break;
        case 2: s = { 0, 0, rgb(149, 149, 149), rgb(68, 68, 68), rgb(108, 94, 181), rgb(184, 199, 111), rgb(149, 149, 149), rgb(68, 68, 68), 0, 0 }; break;
        default: s = { rgb(108, 94, 181), 0, 0, 0xFFFF, rgb(88, 141, 67), 0xFFFF, 0xFFFF, rgb(112, 164, 178), rgb(149, 149, 149), 0 }; break;
      }
      s.hole = 0;
      break;
    case AMIGA:  // copper gradient sky, 12-bit colors
      switch (z) {
        case 0: s = { rgb12(0, 20, 90), rgb12(255, 110, 40), rgb12(255, 221, 0), rgb12(255, 85, 34), rgb12(255, 255, 255), 0, rgb12(255, 136, 0), rgb12(51, 17, 0), rgb12(136, 51, 0), 0 }; break;
        case 1: s = { rgb12(0, 119, 204), rgb12(255, 238, 170), rgb12(255, 255, 204), rgb12(204, 102, 51), rgb12(0, 136, 0), 0, rgb12(221, 170, 85), rgb12(153, 102, 34), rgb12(119, 68, 17), 0 }; break;
        case 2: s = { rgb12(0, 0, 34), rgb12(102, 0, 119), rgb12(221, 221, 255), rgb12(34, 34, 85), rgb12(68, 51, 136), rgb12(255, 221, 0), rgb12(102, 102, 170), rgb12(34, 34, 68), rgb12(17, 17, 51), 0 }; break;
        default: s = { rgb12(0, 34, 102), rgb12(170, 221, 255), 0, rgb12(238, 238, 255), rgb12(0, 102, 51), rgb12(255, 255, 255), rgb12(238, 238, 255), rgb12(136, 153, 204), rgb12(187, 204, 238), 0 }; break;
      }
      s.hole = rgb12(0, 0, 34);
      break;
    case ATARI:  // black with flat color bands
      switch (z) {
        case 0: s = { rgb(24, 26, 80), rgb(80, 26, 24), rgb(252, 188, 116), rgb(60, 60, 130), rgb(40, 90, 40), 0, rgb(92, 186, 92), rgb(60, 130, 60), rgb(40, 90, 40), 0 }; break;
        case 1: s = { rgb(96, 64, 0), rgb(136, 92, 16), rgb(236, 236, 236), rgb(160, 52, 36), rgb(60, 130, 60), 0, rgb(216, 172, 92), rgb(184, 140, 60), rgb(140, 100, 30), 0 }; break;
        case 2: s = { rgb(60, 20, 80), rgb(24, 26, 80), rgb(236, 236, 236), rgb(40, 40, 96), rgb(70, 70, 140), rgb(252, 188, 116), rgb(110, 110, 110), rgb(70, 70, 70), rgb(40, 40, 40), 0 }; break;
        default: s = { rgb(0, 60, 100), rgb(40, 100, 160), 0, rgb(236, 236, 236), rgb(60, 130, 60), rgb(236, 236, 236), rgb(236, 236, 236), rgb(180, 190, 230), rgb(140, 150, 200), 0 }; break;
      }
      s.hole = 0;
      break;
    default:  // VFD: dark glass, everything is unlit ghost except the horizon
      switch (z) {
        case 1: s = { look().pal.bg, look().pal.bg, look().pal.dim, look().pal.ghost, look().pal.ghost, look().pal.dim, look().pal.lit, look().pal.bg, look().pal.ghost, 0 }; break;
        case 2: s = { look().pal.bg, look().pal.bg, look().pal.dim, look().pal.ghost, look().pal.faint, look().pal.dim, look().pal.lit, look().pal.bg, look().pal.ghost, 0 }; break;
        case 3: s = { look().pal.bg, look().pal.bg, 0, look().pal.ghost, look().pal.ghost, look().pal.dim, look().pal.lit, look().pal.bg, look().pal.ghost, 0 }; break;
        default: s = { look().pal.bg, look().pal.bg, 0, look().pal.ghost, look().pal.ghost, look().pal.dim, look().pal.lit, look().pal.bg, look().pal.ghost, 0 }; break;
      }
      s.hole = look().pal.bg;
      break;
  }
  return s;
}

void tri(int cx, int base, int w, int h, uint16_t c)  // stepped triangle
{
  for (int yy = 0; yy < h; yy += 4) {
    int ww = w * (yy + 4) / h;
    ui::fx::canvasFill(surface::canvas(), cx - ww / 2, base - h + yy, ww, 4, c);
  }
}

void sunAt(int cx, int cy, int r, uint16_t c)  // the 2600 has no round shapes
{
  if (look().id == ATARI) ui::fx::canvasFill(surface::canvas(), cx - r, cy - r, 2 * r, 2 * r, c);
  else disc(cx, cy, r, c);
}

void cloud(int cx, int cy, uint16_t c)
{
  if (look().id == ATARI) {  // wide playfield blocks
    ui::fx::canvasFill(surface::canvas(), cx, cy, 64, 12, c);
    ui::fx::canvasFill(surface::canvas(), cx + 16, cy - 8, 32, 8, c);
    return;
  }
  // x and width of each row, top down: two puffs on a flat base (C64 double-wide pixels, Amiga finer rows)
  static const uint8_t PUFF[][2] = { { 28, 12 }, { 22, 24 }, { 18, 32 }, { 10, 44 }, { 6, 56 }, { 2, 64 }, { 0, 68 }, { 2, 64 }, { 8, 52 } };
  int rh = look().id == C64 ? 4 : 3, y = cy - 12;
  for (auto &r : PUFF) {
    ui::fx::canvasFill(surface::canvas(), cx + r[0], y, r[1], rh, c);
    y += rh;
  }
}

void building(int x, int base, int w, int h, uint16_t c, uint16_t win)
{
  ui::fx::canvasFill(surface::canvas(), x, base - h, w, h, c);
  if (!win) return;
  for (int yy = base - h + 8; yy < base - 8; yy += 12) {
    for (int xx = x + 6; xx < x + w - 8; xx += 10) {
      if (((xx * 7 + yy * 3) >> 3) & 1) ui::fx::canvasFill(surface::canvas(), xx, yy, 4, 5, win);
    }
  }
}

void pine(int cx, int base, int h, uint16_t c, uint16_t snow)
{
  tri(cx, base - 6, h * 2 / 3, h - 6, c);
  ui::fx::canvasFill(surface::canvas(), cx - 2, base - 6, 4, 6, c);
  if (snow) ui::fx::canvasFill(surface::canvas(), cx - 2, base - h, 4, 4, snow);
}

void cactus(int x, int base, uint16_t c)
{
  ui::fx::canvasFill(surface::canvas(), x, base - 30, 6, 30, c);
  ui::fx::canvasFill(surface::canvas(), x - 8, base - 22, 8, 4, c);
  ui::fx::canvasFill(surface::canvas(), x - 8, base - 28, 4, 10, c);
  ui::fx::canvasFill(surface::canvas(), x + 6, base - 16, 8, 4, c);
  ui::fx::canvasFill(surface::canvas(), x + 10, base - 24, 4, 12, c);
}

// Backdrop props of a zone, two layers sliding at different speeds.
void drawProps(int z, int cell, const Scene &sn, bool vfd)
{
  switch (z) {
    case 0:  // hills and clouds (VFD: far stars)
      for (int k = 0; k < 4; k++) tri(pmod(k * 260 + 40 - cell / 8, 1040) - 200, GROUND_Y, 200, 34 + (k * 17) % 22, sn.far_c);
      if (vfd) {
        for (int k = 0; k < 6; k++) ui::fx::canvasFill(surface::canvas(), pmod(k * 131 - cell / 8, 760) - 60, 24 + (k * 37) % 70, 3, 3, sn.near_c);
      } else {
        for (int k = 0; k < 3; k++) cloud(pmod(k * 230 + 60 - cell / 6, 760) - 100, 30 + k * 16, look().id == C64 ? px::rgb(108, 94, 181) : sn.near_c);  // white would hide the score
      }
      break;
    case 1:  // desert: mesas, a few cacti, the sun
      if (sn.sun && !vfd) sunAt(470, 70, 26, sn.sun);
      if (vfd) {
        disc(480, 66, 20, look().pal.ghost);
        disc(480, 66, 16, look().pal.bg);
      }
      for (int k = 0; k < 3; k++) {
        int x = pmod(k * 330 - cell / 8, 990) - 150, h = 40 + (k * 13) % 20;
        ui::fx::canvasFill(surface::canvas(), x, GROUND_Y - h, 120, h, sn.far_c);
        ui::fx::canvasFill(surface::canvas(), x + 14, GROUND_Y - h - 8, 92, 8, sn.far_c);
      }
      for (int k = 0; k < 3; k++) cactus(pmod(k * 250 + 90 - cell / 3, 750) - 60, GROUND_Y, sn.near_c);
      break;
    case 2:  // a city: two rows of buildings, lit windows; a moon (top right: the score fills the top left)
      if (sn.sun && !vfd) sunAt(560, 40, 16, sn.sun);
      for (int k = 0; k < 8; k++) {
        int w = 30 + (k * 11) % 26;
        building(pmod(k * 118 - cell / 10, 944) - 80, GROUND_Y, w, 30 + (k * 29) % 46, sn.far_c, 0);
      }
      for (int k = 0; k < 5; k++) {
        int w = 36 + (k * 17) % 24;
        building(pmod(k * 190 + 40 - cell / 4, 950) - 80, GROUND_Y, w, 26 + (k * 23) % 38, sn.near_c, sn.win);
      }
      break;
    default: {  // snow: mountains, pines, flakes falling
      for (int k = 0; k < 3; k++) {
        int x = pmod(k * 330 + 60 - cell / 8, 990) - 150;
        tri(x, GROUND_Y, 240, 64 + (k * 19) % 20, sn.far_c);
      }
      for (int k = 0; k < 6; k++) pine(pmod(k * 150 + 30 - cell / 3, 900) - 40, GROUND_Y, 36 + (k * 7) % 12, sn.near_c, sn.win);
      int64_t t = (esp_timer_get_time() / 1000);
      for (int k = 0; k < 18; k++) ui::fx::canvasFill(surface::canvas(), pmod(k * 97 - cell / 3 + (int)(t / 30), 700) - 30, 6 + pmod(k * 41 + (int)(t / 22), 136), 2, 2, sn.win ? sn.win : 0xFFFF);
      break;
    }
  }
}

void drawBackground(int z, int cell)
{
  Scene sn = sceneFor(z);
  scene_now = sn;
  bool vfd = look().id == VFD;
  switch (look().id) {
    case C64: {
      surface::clear(sn.sky);
      drawProps(z, cell, sn, false);
      ui::fx::canvasFill(surface::canvas(), 0, GROUND_Y, surface::W, 8, sn.g_top);
      ui::fx::canvasFill(surface::canvas(), 0, GROUND_Y + 8, surface::W, surface::H - GROUND_Y - 8, sn.g_body);
      for (int k = 0; k < 14; k++) ui::fx::canvasFill(surface::canvas(), pmod(k * 61 - cell, 700) - 30, GROUND_Y + 14 + (k % 3) * 6, 8, 4, sn.g_dot);
      break;
    }
    case AMIGA: {  // copper bars: the sky is a gradient written scanline by scanline, 12-bit colors
      for (int yy = 0; yy < GROUND_Y; yy += 4) {
        int t = yy * 255 / GROUND_Y;
        uint16_t c;
        if (z == 0) {
          c = t < 128 ? rgb12(0, 20 + t / 3, 90 + t) : rgb12((t - 128) * 2, 50 + (t - 128), 200 - (t - 128) * 2);
          if (t > 190) c = rgb12(255, 110 + (t - 190), 40);
        } else {
          c = mix(sn.sky, sn.sky2, t);
          c = rgb12(((c >> 11) & 31) << 3, ((c >> 5) & 63) << 2, (c & 31) << 3);
        }
        ui::fx::canvasFill(surface::canvas(), 0, yy, surface::W, 4, c);
      }
      if (z == 0) {
        disc(470, GROUND_Y - 6, 30, sn.sun);
        for (int k = 0; k < 4; k++) ui::fx::canvasFill(surface::canvas(), 430, GROUND_Y - 22 + k * 6, 80, 2 + k, sn.far_c);  // the sun is striped
        for (int k = 0; k < 3; k++) tri(pmod(k * 300 + 40 - cell / 8, 900) - 150, GROUND_Y, 160, 26, rgb12(153, 51, 0));
      } else {
        drawProps(z, cell, sn, false);
      }
      ui::fx::canvasFill(surface::canvas(), 0, GROUND_Y, surface::W, surface::H - GROUND_Y, sn.g_body);
      ui::fx::canvasFill(surface::canvas(), 0, GROUND_Y, surface::W, 3, sn.g_top);
      for (int k = 0; k < 10; k++) ui::fx::canvasFill(surface::canvas(), pmod(k * 77 - cell, 700) - 20, GROUND_Y + 10 + (k % 3) * 5, 14, 2, sn.g_dot);
      break;
    }
    case ATARI: {  // flat sky bands and a striped ground, nothing finer than a 2600 could do
      surface::clear(px::rgb(0, 0, 0));
      for (int k = 0; k < 6; k++) ui::fx::canvasFill(surface::canvas(), 0, 24 + k * 14, surface::W, 5, k < 3 ? sn.sky : sn.sky2);
      if (z == 0) {
        ui::fx::canvasFill(surface::canvas(), 300, 30, 54, 54, sn.sun);
        for (int k = 0; k < 5; k++) ui::fx::canvasFill(surface::canvas(), 300, 42 + k * 10, 54, 3, px::rgb(0, 0, 0));
      } else {
        drawProps(z, cell, sn, false);
      }
      for (int yy = GROUND_Y; yy < surface::H; yy += 6) ui::fx::canvasFill(surface::canvas(), 0, yy, surface::W, 6, ((yy - GROUND_Y) / 6) & 1 ? sn.g_body : sn.g_top);
      for (int k = 0; k < 9; k++) ui::fx::canvasFill(surface::canvas(), pmod(k * 83 - cell, 700) - 20, GROUND_Y + 6, 24, 6, sn.g_dot);
      break;
    }
    default: {  // VFD: dark glass, a glowing horizon, dim ticks that slide by
      surface::clear(look().pal.bg);
      drawProps(z, cell, sn, true);
      ui::fx::canvasFill(surface::canvas(), 0, GROUND_Y - 1, surface::W, 4, look().pal.halo);
      ui::fx::canvasFill(surface::canvas(), 0, GROUND_Y, surface::W, 1, look().pal.lit);
      int tw = z == 1 ? 6 : z == 2 ? 26 : z == 3 ? 3 : 18;  // the ticks differ by zone
      for (int k = 0; k < 12; k++) ui::fx::canvasFill(surface::canvas(), pmod(k * 58 - cell, 700) - 30, GROUND_Y + 7 + (k % 3) * 6, tw, z == 3 ? 3 : 2, look().pal.ghost);
      break;
    }
  }
  (void)vfd;
}

Look runnerLook()
{
  using px::rgb;
  switch (look().id) {
    case C64: return { 0xFFFF, rgb(184, 105, 98), 0, false, 0 };
    case AMIGA: return { 0xFFFF, rgb12(255, 136, 0), 0, false, 0 };
    case ATARI: return { rgb(252, 188, 116), rgb(236, 236, 236), rgb(208, 128, 92), false, 0 };
    default: return { look().pal.lit, look().pal.hot, 0, true, look().pal.halo };
  }
}

// Colors of every enemy in every theme. Hazards are bright and warm against the cool sky of every zone; the VFD draws
// them all as glowing magenta rims with a cyan detail, the colored themes tell the families apart: crawlers green, flyers
// yellow, the archer and its arrow red/white, overhead beams striped.
Look obstacleLook(int type)
{
  using px::rgb;
  switch (look().id) {
    case C64:
      switch (type) {
        case PUDDLE: return { rgb(112, 164, 178), 0xFFFF, 0, false, 0 };
        case BIRD: return { rgb(184, 105, 98), 0xFFFF, 0, false, 0 };
        case BUG: return { rgb(154, 210, 132), rgb(53, 40, 121), 0, false, 0 };
        case HOPPER: return { rgb(154, 210, 132), 0xFFFF, 0, false, 0 };
        case SWARM: return { rgb(184, 199, 111), rgb(111, 79, 37), 0, false, 0 };
        case WASP: return { rgb(184, 199, 111), 0, 0, false, 0 };
        case ARCHER: return { rgb(184, 105, 98), 0xFFFF, 0, false, 0 };
        case ARROW: return { 0xFFFF, rgb(184, 199, 111), 0, false, 0 };
        case BEAM: return { 0xFFFF, rgb(184, 105, 98), 0, false, 0 };
        default: return { rgb(184, 199, 111), rgb(111, 79, 37), 0, false, 0 };
      }
    case AMIGA:
      switch (type) {
        case PUDDLE: return { rgb12(0, 170, 255), rgb12(255, 255, 255), 0, false, 0 };
        case BIRD: return { rgb12(170, 68, 255), rgb12(255, 255, 255), 0, false, 0 };
        case BUG: return { rgb12(51, 255, 102), rgb12(0, 51, 0), 0, false, 0 };
        case HOPPER: return { rgb12(153, 255, 51), rgb12(0, 68, 0), 0, false, 0 };
        case SWARM: return { rgb12(255, 221, 0), rgb12(51, 17, 0), 0, false, 0 };
        case WASP: return { rgb12(255, 221, 0), rgb12(0, 0, 0), 0, false, 0 };
        case ARCHER: return { rgb12(255, 51, 85), rgb12(255, 255, 255), 0, false, 0 };
        case ARROW: return { rgb12(255, 255, 255), rgb12(255, 221, 0), 0, false, 0 };
        case BEAM: return { rgb12(221, 136, 51), rgb12(255, 255, 255), 0, false, 0 };
        default: return { rgb12(255, 136, 0), rgb12(51, 17, 0), 0, false, 0 };
      }
    case ATARI:
      switch (type) {
        case PUDDLE: return { rgb(68, 120, 200), rgb(160, 200, 252), 0, false, 0 };
        case BIRD: return { rgb(160, 160, 200), rgb(236, 236, 236), rgb(120, 120, 170), false, 0 };
        case BUG: return { rgb(252, 188, 116), rgb(160, 52, 36), rgb(208, 128, 92), false, 0 };
        case HOPPER: return { rgb(92, 186, 92), rgb(236, 236, 236), rgb(60, 130, 60), false, 0 };
        case SWARM: return { rgb(252, 188, 116), rgb(200, 72, 48), 0, false, 0 };
        case WASP: return { rgb(252, 188, 116), rgb(0, 0, 0), rgb(208, 128, 92), false, 0 };
        case ARCHER: return { rgb(200, 72, 48), rgb(236, 236, 236), rgb(160, 52, 36), false, 0 };
        case ARROW: return { rgb(236, 236, 236), rgb(252, 188, 116), 0, false, 0 };
        case BEAM: return { rgb(160, 160, 200), rgb(236, 236, 236), rgb(120, 120, 170), false, 0 };
        default: return { rgb(200, 72, 48), rgb(252, 188, 116), rgb(160, 52, 36), false, 0 };
      }
    default:
      if (type == PUDDLE) return { look().pal.lit, look().pal.dim, 0, true, look().pal.halo };
      return { look().pal.hot, look().pal.lit, 0, true, look().pal.hoth };
  }
}

uint16_t guide() { return obstacleLook(ARROW).body; }  // color of the dotted telegraphs

void drawObstacles(const RW &world, float d, int s)
{
    int64_t now = (esp_timer_get_time() / 1000);
  bool wing = (now / 150) & 1;
  int gy = GROUND_Y;
  const Scene &sn = scene_now;
  // pits and ledges first: they are part of the ground
  for (const RW::Ob &o : world.obs) {
    if (!o.alive || (o.type != PIT && o.type != LEDGE)) continue;
    int x = RUNNER_SX + (int)((o.x - d) * s), w = (int)(o.w * s);
    if (x > surface::W || x + w < 0) continue;
    if (o.type == PIT) {
      ui::fx::canvasFill(surface::canvas(), x, gy, w, surface::H - gy, sn.hole);
      ui::fx::canvasFill(surface::canvas(), x - 2, gy, 2, 10, sn.g_top);  // the rims
      ui::fx::canvasFill(surface::canvas(), x + w, gy, 2, 10, sn.g_top);
      if (look().id == VFD) {
        ui::fx::canvasFill(surface::canvas(), x, gy - 1, w, 4, look().pal.bg);
        ui::fx::canvasFill(surface::canvas(), x - 1, gy - 1, 2, 8, look().pal.lit);
        ui::fx::canvasFill(surface::canvas(), x + w - 1, gy - 1, 2, 8, look().pal.lit);
      } else {
        for (int k = 0; k < w / 16; k++) ui::fx::canvasFill(surface::canvas(), x + 6 + k * 16, surface::H - 8, 8, 4, obstacleLook(BEAM).accent);  // spikes' tips at the bottom
      }
    } else {
      int h = (int)(world.ledge_ht * s);
      ui::fx::canvasFill(surface::canvas(), x, gy - h, w, h, sn.g_body);
      ui::fx::canvasFill(surface::canvas(), x, gy - h, w, 4, sn.g_top);
      if (look().id == VFD) {
        ui::fx::canvasFill(surface::canvas(), x, gy - h - 1, w, 4, look().pal.halo);
        ui::fx::canvasFill(surface::canvas(), x, gy - h, w, 1, look().pal.lit);
        ui::fx::canvasFill(surface::canvas(), x, gy - h, 1, h, look().pal.lit);
        ui::fx::canvasFill(surface::canvas(), x + w - 1, gy - h, 1, h, look().pal.lit);
      }
    }
  }
  for (const RW::Ob &o : world.obs) {
    if (!o.alive || o.type == PIT || o.type == LEDGE) continue;
    int x = RUNNER_SX + (int)((o.x - d) * s);
    int w = (int)(o.w * s);
    if (x > surface::W + 20 || x + w < -20) continue;
    Look lk = obstacleLook(o.type);
    switch (o.type) {
      case PUDDLE: drawSprite(Spr SPR(PUDDLE_S), x, gy, s, lk); break;
      case CRATE: drawSprite(Spr SPR(CRATE_S), x, gy, s, lk); break;
      case TALL: drawSprite(Spr SPR(TALL_S), x, gy, s, lk); break;
      case BIRD: drawSprite(wing ? Spr SPR(BIRD_B) : Spr SPR(BIRD_A), x, gy - (int)(1.5f * s), s, lk); break;
      case BUG: drawSprite(((now / 110) & 1) ? Spr SPR(BUG_B) : Spr SPR(BUG_A), x, gy, s, lk); break;
      case HOPPER: drawSprite(o.y > 0.6f ? Spr SPR(HOP_A) : Spr SPR(HOP_G), x, gy - (int)(o.y * s), s, lk); break;
      case SWARM: drawSprite(Spr SPR(SWARM_S), x, gy - (int)(7.0f * s) - (((now / 90) & 1) ? 0 : s), s, lk); break;
      case WASP: {
        // the path it will dive along, dotted: the wasp follows these dots
        float dxr = o.x - (world.dist + world.run_x0);
        for (float p = dxr - 8; p > 4; p -= 9) {
          int px_ = RUNNER_SX + (int)((p + world.run_x0 + 4) * s), py_ = gy - (int)((world.wasp_y(p) + 2.2f) * s);
          if (px_ < surface::W) ui::fx::canvasFill(surface::canvas(), px_, py_, 3, 3, guide());
        }
        drawSprite(wing ? Spr SPR(WASP_B) : Spr SPR(WASP_A), x, gy - (int)(o.y * s), s, lk);
        break;
      }
      case BEAM: {
        int top = gy - (int)(world.beam_hb * s) - 4 * s;  // the beam hangs from two chains
        for (int cx : { x + 3 * s, x + (int)o.w * s - 4 * s }) {
          for (int yy = 0; yy < top; yy += 3 * s) ui::fx::canvasFill(surface::canvas(), cx, yy, s, 2 * s, lk.accent);
        }
        drawSprite(Spr SPR(BEAM_S), x, gy - (int)(world.beam_hb * s), s, lk);
        break;
      }
      case ARROW: drawSprite(Spr SPR(ARROW_S), x, gy - (int)(o.y * s), s, lk); break;
      case ARCHER: {
        bool low = o.var == 1, drawing = o.active && !o.fired && o.t > 0.12f;
        if (o.active && !o.fired) {  // the lane the arrow will fly along, dotted, blinking once the bow is nearly drawn
          bool show = o.t < 0.35f || ((now / 70) & 1);
          int ly = gy - (int)((low ? 2.5f : 8.5f) * s);
          if (show) {
            for (int px_ = x - 4 * s; px_ > RUNNER_SX + 10 * s; px_ -= 7 * s) ui::fx::canvasFill(surface::canvas(), px_, ly, 2 * s, 2, guide());
          }
        }
        const Spr &sp = low ? (drawing ? Spr SPR(ARCHER_LO_D) : Spr SPR(ARCHER_LO_I)) : (drawing ? Spr SPR(ARCHER_HI_D) : Spr SPR(ARCHER_HI_I));
        drawSprite(sp, x, gy, s, lk);
        break;
      }
      default: break;
    }
  }
}

void drawRunner(const RW &w, int s)
{
    bool duck = w.ducking;
  const char *const *rows = !w.on_ground ? RUN_J : (((int)(w.dist / 6.0f)) & 1) ? RUN_B : RUN_A;
  int n = 12;
  if (duck) rows = RUN_D, n = 6;
  if (w.ready) rows = RUN_B, n = 12;
  int yb = GROUND_Y - (int)(w.y * s);
  Look lk = runnerLook();
  if (w.dead) {  // the runner flashes the accent color
    lk.body = lk.accent;
    lk.band = 0;
  }
  drawSprite(rows, n, RUNNER_SX, yb, s, lk);
}

// The world: scenery, obstacles, the runner. Everything over it (score, panels, the C64 frame) is the screen's.
void worldDrawOf(const RW &w)
{
    int s = sc();
  drawBackground(w.zone, (int)(w.dist * s));
  drawObstacles(w, w.dist, s);
  drawRunner(w, s);
}

}  // namespace

int runnerScale() { return look().id == C64 ? 5 : 4; }

void runnerWorldDraw(const model::RunnerWorld &w) { worldDrawOf(w); }

bool runnerWorldAnimated(const model::RunnerWorld &w)
{
  if (w.zone == 3) return true;
  for (const RW::Ob &o : w.obs) {  // the ones drawObstacles animates by the clock
    bool flaps = o.type == BIRD || o.type == BUG || o.type == SWARM || o.type == WASP || o.type == ARCHER;
    if (o.alive && flaps && o.x < w.dist + w.view) return true;
  }
  return false;
}

}  // namespace scenes
