#include "sky.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include "look.h"

namespace scenes {

using model::Sky;

static constexpr int SKY_C = SKY_COLS, SKY_R = SKY_ROWS;
static uint16_t (*sky)[SKY_C];  // the cells being drawn

static uint32_t hash32(uint32_t v)
{
  v ^= v >> 16;
  v *= 0x7feb352d;
  v ^= v >> 15;
  v *= 0x846ca68b;
  return v ^ (v >> 16);
}

static void put(int c, int r, uint16_t col)
{
  if (c >= 0 && c < SKY_C && r >= 0 && r < SKY_R) sky[r][c] = col;
}

static float wrap(float v, float span)
{
  v = fmodf(v, span);
  return v < 0 ? v + span : v;
}

// Puffy cloud shape inside a w x h box: four overlapping puffs on a flat base.
static bool inCloud(float lx, float ly, float w, float h)
{
  if (ly < 0 || ly > h - 1 || lx < 0 || lx > w) return false;
  auto in = [&](float cx, float cy, float r) { return (lx - cx) * (lx - cx) + (ly - cy) * (ly - cy) <= r * r; };
  return in(0.20f * w, 0.70f * h, 0.30f * h) || in(0.42f * w, 0.45f * h, 0.45f * h) ||
         in(0.66f * w, 0.52f * h, 0.40f * h) || in(0.84f * w, 0.72f * h, 0.28f * h) ||
         (lx >= 0.20f * w && lx <= 0.84f * w && ly >= 0.70f * h);
}

// Filled cloud with a lit rim; it hides whatever was stamped behind it.
static void stampCloud(float x, int y, int w, int h, uint16_t fill, uint16_t edge)
{
  for (int r = std::max(0, y); r < std::min(SKY_R, y + h); r++) {
    for (int c = std::max(0, (int)floorf(x)); c < std::min(SKY_C, (int)ceilf(x + w) + 1); c++) {
      float lx = c - x, ly = r - y;
      if (!inCloud(lx, ly, w, h)) continue;
      bool rim = !inCloud(lx - 1, ly, w, h) || !inCloud(lx + 1, ly, w, h) || !inCloud(lx, ly - 1, w, h) ||
                 !inCloud(lx, ly + 1, w, h);
      sky[r][c] = rim ? edge : fill;
    }
  }
}

// A row of clouds wrapping around the sky: n clouds of w x h at row y, drifting right at speed cells per second.
static void cloudRow(uint32_t t, int n, int w, int h, int y, float speed, int seed, uint16_t fill, uint16_t edge)
{
  float span = SKY_C + w + 6;
  for (int i = 0; i < n; i++) {
    float x = wrap(i * span / n + seed + t * speed / 1000.0f, span) - w - 3;
    int dy = (int)(hash32(seed * 7 + i) % 5) - 2;
    stampCloud(x, y + dy, w, h, fill, edge);
  }
}

// A low, closed cloud deck for rain and snow: two layers, the front one lit.
static void overcast(uint32_t t, bool flash)
{
  cloudRow(t, 4, 40, 16, -6, 0.5f, 11, scenes::look().pal.ghost, scenes::look().pal.dim);
  cloudRow(t, 3, 48, 18, -2, 0.9f, 40, flash ? scenes::look().pal.dim : scenes::look().pal.halo, flash ? scenes::look().pal.hot : scenes::look().pal.lit);
}

static void sun(int cx, int cy, int rad, uint32_t t)
{
  for (int k = 0; k < 12; k++) {  // rays, turning slowly
    float a = k * M_PI / 6 + t * 0.00012f;
    int len = k % 2 ? 2 : 4;
    for (int d = rad + 3; d < rad + 3 + len; d++) put(cx + lroundf(cosf(a) * d), cy + lroundf(sinf(a) * d), scenes::look().pal.dim);
  }
  for (int r = -rad; r <= rad; r++) {
    // synthwave stripes, wider towards the bottom
    if (r > rad / 4 && ((r - rad / 4) % 3 == 1 || (r > rad / 2 && (r - rad / 4) % 3 == 2))) continue;
    for (int c = -rad; c <= rad; c++) {
      if (c * c + r * r <= rad * rad + rad) put(cx + c, cy + r, scenes::look().pal.hot);
    }
  }
}

static void stars(uint32_t t, int n)
{
  for (int i = 0; i < n; i++) {
    uint32_t h = hash32(i + 1);
    int c = h % SKY_C, r = (h >> 8) % SKY_R;
    uint32_t tw = (t / 400 + (h >> 16)) % 9;
    if (tw < 7) put(c, r, tw == 0 ? scenes::look().pal.lit : (i % 3 ? scenes::look().pal.ghost : scenes::look().pal.dim));
  }
  uint32_t ph = t % 11000;  // a shooting star every 11 s
  if (ph < 700) {
    uint32_t h = hash32(t / 11000);
    float p = ph / 700.0f;
    int c0 = 10 + h % 50, r0 = 2 + (h >> 8) % 6;
    for (int k = 0; k < 6; k++) {
      float q = p - k * 0.04f;
      if (q < 0) break;
      put(c0 + lroundf(q * 40), r0 + lroundf(q * 14), k == 0 ? scenes::look().pal.hot : scenes::look().pal.dim);
    }
  }
}

static void moon(int cx, int cy, int rad)
{
  for (int r = -rad; r <= rad; r++) {
    for (int c = -rad; c <= rad; c++) {
      if (c * c + r * r > rad * rad + rad) continue;
      int bc = c - rad / 2 - 1, br = r + rad / 3;  // the bite that makes it a crescent
      put(cx + c, cy + r, bc * bc + br * br <= rad * rad ? scenes::look().pal.ghost : scenes::look().pal.lit);
    }
  }
}

static void rain(uint32_t t, int n, float rows_per_s, float slant, bool streak)
{
  for (int i = 0; i < n; i++) {
    uint32_t h = hash32(i * 13 + 5);
    float y = 8 + wrap((h >> 8) % 26 + t * rows_per_s / 1000.0f, 27);
    float x = (h % (SKY_C + 12)) - (y - 8) * slant;
    int c = lroundf(x), r = (int)y;
    put(c, r, scenes::look().pal.lit);
    if (streak) put(lroundf(x + slant), r - 1, scenes::look().pal.dim);
  }
}

static void snow(uint32_t t)
{
  for (int i = 0; i < 42; i++) {
    uint32_t h = hash32(i * 29 + 3);
    float y = 9 + wrap((h >> 8) % 25 + t * 3.2f / 1000.0f * (1 + (h >> 20) % 3 * 0.3f), 26);
    int c = lroundf((h % SKY_C) + sinf(t * 0.0012f + i) * 1.6f), r = (int)y;
    if (i % 3 == 0) {  // a big flake
      put(c, r, scenes::look().pal.lit);
      put(c - 1, r, scenes::look().pal.dim);
      put(c + 1, r, scenes::look().pal.dim);
      put(c, r - 1, scenes::look().pal.dim);
      put(c, r + 1, scenes::look().pal.dim);
    } else {
      put(c, r, i % 2 ? scenes::look().pal.lit : scenes::look().pal.dim);
    }
  }
}

// A forked bolt every 4.6 s; true during its first flash.
static bool bolt(uint32_t t)
{
  uint32_t ph = t % 4600;
  if (ph > 300) return false;
  uint32_t seed = t / 4600;
  int c = 14 + hash32(seed) % 76;
  for (int r = 12; r < SKY_R; r++) {
    c += (int)(hash32(seed * 31 + r) % 3) - 1;
    put(c, r, scenes::look().pal.hot);
    if (r == 20) {  // a short fork
      for (int k = 1; k < 6; k++) put(c + k, r + k, scenes::look().pal.hot);
    }
  }
  return ph < 90;
}

static void fog(uint32_t t)
{
  for (int k = 0; k < 8; k++) {
    int r = 2 + k * 4 + (k % 2);
    float off = t * (0.8f + k * 0.25f) / 1000.0f * (k % 2 ? 1 : -1);
    int len = 9 + (k * 5) % 8;
    for (int c = 0; c < SKY_C; c++) {
      if (wrap(c + off + k * 7, 24) < len) put(c, r, k % 2 ? scenes::look().pal.dim : scenes::look().pal.halo);
    }
  }
}

void skyCells(uint16_t (*cells)[SKY_COLS], Sky s, bool day, uint32_t t)
{
  sky = cells;
  memset(cells, 0, sizeof(uint16_t) * SKY_ROWS * SKY_COLS);
  switch (s) {
    case Sky::Clear:
      if (day) {
        sun(50, 17, 10, t);
      } else {
        stars(t, 60);
        moon(66, 13, 9);
      }
      break;
    case Sky::PartCloud:
      if (day) {
        sun(34, 15, 9, t);
      } else {
        stars(t, 40);
        moon(34, 12, 8);
      }
      cloudRow(t, 2, 40, 16, 13, 1.1f, 30, scenes::look().pal.halo, scenes::look().pal.lit);
      break;
    case Sky::Cloud:
      cloudRow(t, 4, 40, 16, 0, 0.5f, 11, scenes::look().pal.ghost, scenes::look().pal.dim);
      cloudRow(t, 3, 48, 18, 9, 0.9f, 40, scenes::look().pal.halo, scenes::look().pal.lit);
      cloudRow(t, 2, 44, 17, 18, 1.4f, 77, scenes::look().pal.halo, scenes::look().pal.lit);
      break;
    case Sky::Fog: fog(t); break;
    case Sky::Drizzle:
      rain(t, 28, 9, 0.15f, false);
      overcast(t, false);
      break;
    case Sky::Rain:
      rain(t, 55, 16, 0.3f, true);
      overcast(t, false);
      break;
    case Sky::Shower:
      rain(t, 90, 22, 0.5f, true);
      overcast(t, false);
      break;
    case Sky::Snow:
      snow(t);
      overcast(t, false);
      break;
    case Sky::Storm: {
      rain(t, 80, 22, 0.5f, true);
      bool flash = bolt(t);
      overcast(t, flash);
      break;
    }
    default: stars(t, 20); break;
  }
}

}  // namespace scenes
