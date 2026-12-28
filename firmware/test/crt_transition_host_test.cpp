// Host test of ui/fx/crt_transition: every frame of both kinds is pixel-identical to the blocking collapse()/unfold()
// it replaces (Touch349Board.cpp before stage 4, copied below as the reference).
// g++ -std=c++17 -O1 -Wall -Wextra -I firmware/src firmware/test/crt_transition_host_test.cpp firmware/src/ui/fx/crt_transition.cpp

#include "ui/fx/crt_transition.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace crt = ui::fx::crt;

namespace ref {
static inline uint16_t mix565(uint16_t a, uint16_t b, int w)
{
  int r = (a >> 11) + ((((b >> 11) - (a >> 11)) * w) >> 8);
  int g = ((a >> 5) & 63) + (((((b >> 5) & 63) - ((a >> 5) & 63)) * w) >> 8);
  int bl = (a & 31) + ((((b & 31) - (a & 31)) * w) >> 8);
  return (uint16_t)((r << 11) | (g << 5) | bl);
}
static void fill565(uint16_t *buf, uint16_t color, int count)
{
  for (int i = 0; i < count; i++) buf[i] = color;
}
static float easeOutQuart(float t)
{
  float u = 1 - t;
  return 1 - u * u * u * u;
}
static void drawSqueeze(uint16_t *dst, const uint16_t *src, int w, int h, float t, uint16_t bg, uint16_t ink)
{
  int band = std::max(2, (int)lroundf(h * (1 - t)));
  int glow = (int)(t * t * 256);
  int top = (h - band) / 2;
  fill565(dst, bg, w * h);
  for (int y = 0; y < band; y++) {
    const uint16_t *row = src + ((y * h) / band) * w;
    uint16_t *out = dst + (top + y) * w;
    for (int x = 0; x < w; x++) out[x] = mix565(row[x], ink, glow);
  }
}
static void drawLine(uint16_t *dst, int w, int h, int line_w, uint16_t bg, uint16_t ink)
{
  fill565(dst, bg, w * h);
  int x0 = (w - line_w) / 2;
  for (int y = h / 2 - 1; y <= h / 2; y++) fill565(dst + y * w + x0, ink, line_w);
}
// The frames collapse() and unfold() pushed, in order.
static std::vector<std::vector<uint16_t>> collapse(const uint16_t *from, int W, int H, uint16_t BG, uint16_t INK)
{
  std::vector<std::vector<uint16_t>> out;
  std::vector<uint16_t> a(W * H);
  for (int f = 1; f <= 6; f++) {
    drawSqueeze(a.data(), from, W, H, easeOutQuart((float)f / 6), BG, INK);
    out.push_back(a);
  }
  for (int f = 1; f <= 4; f++) {
    float t = easeOutQuart((float)f / 4);
    drawLine(a.data(), W, H, std::max(6, (int)lroundf(W * (1 - t))), BG, INK);
    out.push_back(a);
  }
  return out;
}
static std::vector<std::vector<uint16_t>> unfold(const uint16_t *to, int W, int H, uint16_t BG, uint16_t INK)
{
  std::vector<std::vector<uint16_t>> out;
  std::vector<uint16_t> a(W * H);
  drawLine(a.data(), W, H, 6, BG, INK);
  out.push_back(a);
  for (int f = 1; f <= 4; f++) {
    float t = easeOutQuart((float)f / 4);
    drawLine(a.data(), W, H, std::max(6, (int)lroundf(W * t)), BG, INK);
    out.push_back(a);
  }
  for (int f = 5; f >= 1; f--) {
    drawSqueeze(a.data(), to, W, H, 1 - easeOutQuart(1 - (float)f / 6), BG, INK);
    out.push_back(a);
  }
  return out;
}
}  // namespace ref

int main()
{
  const int W = 640, H = 172;
  const uint16_t BG = 0x1081, INK = 0xF77C;
  std::vector<uint16_t> pic(W * H), dst(W * H);
  for (int i = 0; i < W * H; i++) pic[i] = (uint16_t)(i * 2654435761u >> 16);
  int fails = 0;
  auto c = ref::collapse(pic.data(), W, H, BG, INK);
  auto u = ref::unfold(pic.data(), W, H, BG, INK);
  if ((int)c.size() != crt::FRAMES || (int)u.size() != crt::FRAMES) {
    std::printf("FAIL frame count %zu %zu\n", c.size(), u.size());
    return 1;
  }
  for (int i = 0; i < crt::FRAMES; i++) {
    crt::draw(crt::Kind::Collapse, i, pic.data(), dst.data(), W, H, BG, INK);
    if (memcmp(dst.data(), c[i].data(), W * H * 2)) std::printf("FAIL collapse frame %d\n", i), fails++;
    crt::draw(crt::Kind::Unfold, i, pic.data(), dst.data(), W, H, BG, INK);
    if (memcmp(dst.data(), u[i].data(), W * H * 2)) std::printf("FAIL unfold frame %d\n", i), fails++;
  }
  if (fails) return 1;
  std::printf("crt_transition: OK\n");
  return 0;
}
