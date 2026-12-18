#ifdef BOARD_TOUCH349
#include "ClockFaces.h"
#include <math.h>
#include <stdio.h>
#include "../../../core/Str.h"
#include <algorithm>
#include <esp_timer.h>
#include "Theme.h"
#include "ThemeFonts.h"

using namespace vfd;
using px::rgb;

namespace {
constexpr uint16_t WHITE = rgb(255, 255, 255);
constexpr uint16_t ORANGE = rgb(255, 153, 0);
constexpr uint16_t YELLOW = rgb(184, 199, 111);
constexpr uint16_t BASIC = rgb(108, 94, 181);
constexpr uint16_t BASIC_DIM = rgb(112, 164, 178);
static const uint8_t DIGITS[10][5] = {
    { 7, 5, 5, 5, 7 }, { 2, 6, 2, 2, 7 }, { 7, 1, 7, 4, 7 }, { 7, 1, 7, 1, 7 },
    { 5, 5, 7, 1, 1 }, { 7, 4, 7, 1, 7 }, { 7, 4, 7, 5, 7 }, { 7, 1, 1, 1, 1 },
    { 7, 5, 7, 5, 7 }, { 7, 5, 7, 1, 7 }
};
const uint16_t CHROME[] = {
  rgb(255, 255, 255), rgb(255, 255, 255), rgb(255, 255, 255), rgb(255, 255, 255),
  rgb(255, 255, 238), rgb(255, 255, 238), rgb(255, 255, 238), rgb(255, 255, 238),
  rgb(255, 238, 221), rgb(255, 238, 204), rgb(255, 238, 187), rgb(255, 221, 187),
  rgb(255, 221, 170), rgb(255, 221, 153), rgb(255, 204, 136), rgb(255, 204, 119),
  rgb(255, 187, 102), rgb(187, 102, 68), rgb(170, 68, 68), rgb(238, 119, 102),
  rgb(255, 136, 102), rgb(238, 119, 119), rgb(238, 119, 119), rgb(238, 102, 119),
  rgb(221, 102, 136), rgb(221, 85, 136), rgb(221, 85, 136), rgb(204, 85, 136),
  rgb(204, 85, 153), rgb(187, 68, 153), rgb(170, 68, 153), rgb(170, 68, 153),
  rgb(153, 68, 153), rgb(136, 51, 136), rgb(136, 51, 136), rgb(119, 51, 136)
};

// Keep the mockup's own lowercase and Turkish glyphs, rather than VFD's accent synthesis.
uint32_t codepoint(const char *&s)
{
  uint8_t c = *s++;
  if (c < 128) return c;
  int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
  uint32_t cp = c & (0x3f >> n);
  while (n-- && *s) cp = (cp << 6) | (*s++ & 0x3f);
  return cp;
}

void label(const std::string &s, int x, int y, uint16_t color, bool shadow = false, int pitch = 2, int advance = 0)
{
  const Font &font = *style().font;
  if (&font == &VFD_FONT) {
    if (shadow) text(s.c_str(), x + 2, y + 2, pitch, { 0 });
    text(s.c_str(), x, y, pitch, { color });
    return;
  }
  auto draw = [&](int dx, int dy, uint16_t c) {
    const char *p = s.c_str();
    int cx = x;
    while (*p) {
      const uint8_t *rows = font.rows(codepoint(p));
      if (!rows) rows = font.rows('?');
      if (rows) for (int r = 0; r < 8; r++) for (int col = 0; col < 8; col++)
        if (rows[r] & (0x80 >> col)) rect(cx + col * pitch + dx, y + r * pitch + dy, pitch, pitch, c);
      cx += advance ? advance : 8 * pitch;
    }
  };
  if (shadow) draw(2, 2, 0);
  draw(0, 0, color);
}

void panel(int x0, int y0, int w, int h)
{
  for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) {
    uint16_t &c = canvas()[y * W + x];
    c = (c & 0xf7de) >> 1;
  }
  rect(x0, y0, w, 2, rgb(153, 153, 170));
  rect(x0, y0, 2, h, rgb(153, 153, 170));
  rect(x0, y0 + h - 2, w, 2, 0);
  rect(x0 + w - 2, y0, 2, h, 0);
}

}  // namespace

void ClockFaces_Banner(const std::string &line)
{
  Style saved = style();
  theme::Id t = theme::current();
  if (t != theme::VFD) setStyle({ t == theme::ATARI ? &VFD_FONT : t == theme::AMIGA ? &AMIGA_FONT : &C64_FONT, false, false, false });
  bool vfdFont = style().font == &VFD_FONT && t == theme::VFD;
  int pitch = 2, w = vfdFont ? textWidth(line.c_str(), 2) : MachineTextWidth(line);
  if (!vfdFont && w > W - 80) pitch = 1, w /= 2;  // a long line in the machine fonts: half-size glyphs
  int bw = std::min(W - 40, w + 40), bx = (W - bw) / 2, by = 128, bh = 32;
  uint16_t ink;
  noClip();
  if (t == theme::VFD) {
    rect(bx, by, bw, bh, BG);
    frame(bx, by, bw, bh, DIM);
    ink = LIT;
  } else if (t == theme::AMIGA) {
    panel(bx, by, bw, bh);
    ink = WHITE;
  } else if (t == theme::ATARI) {
    rect(bx, by, bw, bh, 0);
    frame(bx, by, bw, bh, rgb(144, 144, 144));
    ink = rgb(236, 236, 236);
  } else {
    rect(bx, by, bw, bh, 0);
    frame(bx, by, bw, bh, BASIC);
    ink = BASIC_DIM;
  }
  label(line, bx + (bw - w) / 2, by + (pitch == 1 ? 12 : 9), ink, t == theme::AMIGA && pitch == 2, pitch);
  setStyle(saved);
}
void MachineLabel(const std::string &s, int x, int y, uint16_t color, bool shadow) { label(s, x, y, color, shadow); }
void MachinePanel(int x, int y, int w, int h) { panel(x, y, w, h); }

std::string MachineFit(const std::string &s, int cells)
{
  const char *p = s.c_str(), *begin = p;
  while (*p && cells-- > 0) codepoint(p);
  return str::sub(s, 0, p - begin);
}

int MachineTextWidth(const std::string &s)
{
  const char *p = s.c_str(); int n = 0;
  while (*p) { codepoint(p); n++; }
  return n * 16;
}

uint8_t MachineGlyphRow(const uint8_t *rows, uint32_t ch, int r) { return ch == '0' && r >= 2 && r <= 5 ? rows[1] : rows[r]; }

int MachineBlockText(const std::string &s, int x, int y, bool draw)
{
  const char *p = s.c_str(); int advance = 0, right = 0;
  while (*p) {
    uint32_t ch = codepoint(p);
    const uint8_t *rows = C64_FONT.rows(ch);
    int shift = ch == ':' ? -16 : 0;
    if (rows) for (int r = 0; r < 7; r++) {
      uint8_t bits = MachineGlyphRow(rows, ch, r);
      for (int c = 0; c < 8; c++) if (bits & (0x80 >> c)) {
        right = std::max(right, advance + shift + (c + 1) * 8);
        if (draw) rect(x + advance + shift + c * 8, y + r * 8, 8, 8, BASIC);
      }
    }
    advance += ch == ':' ? 32 : 64;
  }
  return right;
}

void MachineTemperature(const std::string &s, int x, int y, bool amiga, bool atari)
{
  int sx = atari ? 16 : 8, sy = atari ? 14 : 8;
  const Font &font = amiga ? AMIGA_FONT : C64_FONT;
  for (int pass = 0; pass < 3; pass++) {
    int cx = x;
    for (unsigned i = 0; i < s.length(); i++) {
      char ch = s[i];
      const uint8_t *rows = atari ? nullptr : font.rows(ch);
      for (int r = 0; r < (atari ? 5 : 8); r++) for (int c = 0; c < (atari ? 3 : 8); c++) {
        bool on = atari ? (ch == '-' ? r == 2 : ch >= '0' && ch <= '9' && (DIGITS[ch-'0'][r] & (4 >> c)))
                        : rows && (MachineGlyphRow(rows, ch, r) & (0x80 >> c));
        if (!on) continue;
        int xx = cx + c*sx, yy = y + r*sy;
        if (pass == 0) rect(xx+4, yy+4, sx, sy, 0);
        else if (pass == 1) rect(xx-2, yy-2, sx+4, sy+4, 0);
        else if (pass == 2) for (int j=0;j<sy;j+=2)
          rect(xx, yy+j, sx, 2, atari ? rgb(164-r*15,224-r*17,252-r*15) : CHROME[std::min((r*sy+j)/2,35)]);
      }
      cx += 64;
    }
    int dx = cx + 4;
    uint16_t col = atari ? rgb(236,236,236) : WHITE;
    int d = pass == 0 ? 4 : 0, edge = pass == 1 ? 2 : 0;
    uint16_t ink = pass == 2 ? col : 0;
    rect(dx+d-edge, y+d-edge, 16+2*edge, 4+2*edge, ink);
    rect(dx+d-edge, y+12+d-edge, 16+2*edge, 4+2*edge, ink);
    rect(dx+d-edge, y+d-edge, 4+2*edge, 16+2*edge, ink);
    rect(dx+12+d-edge, y+d-edge, 4+2*edge, 16+2*edge, ink);
  }
}

#endif
