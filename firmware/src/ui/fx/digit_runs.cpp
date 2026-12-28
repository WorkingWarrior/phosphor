#include "digit_runs.h"

#include "glyphs.h"

namespace ui::fx {

namespace {

using theme::DigitFace;

const uint8_t FLAT[10][5] = { { 7, 5, 5, 5, 7 }, { 2, 6, 2, 2, 7 }, { 7, 1, 7, 4, 7 }, { 7, 1, 7, 1, 7 },
                              { 5, 5, 7, 1, 1 }, { 7, 4, 7, 1, 7 }, { 7, 4, 7, 5, 7 }, { 7, 1, 1, 1, 1 },
                              { 7, 5, 7, 5, 7 }, { 7, 5, 7, 1, 7 } };

struct Out {
  Run *out;
  int max, n;
  void add(int x, int y, int w, int h, int row, int rows, RunKind k)
  {
    if (n < max && w > 0 && h > 0) out[n] = { (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, (uint8_t)row, (uint8_t)rows, k };
    n++;
  }
};

// Seven segments a..g of one digit (the legacy vfd::segBoxes geometry).
void segBoxes(int x, int y, int w, int h, int t, int16_t box[7][4])
{
  int hh = (h + 1) / 2, v = hh - t - (t + 1) / 2 - 2;
  const int b[7][4] = { { x + t + 1, y, w - 2 * t - 2, t },
                        { x + w - t, y + t + 1, t, v },
                        { x + w - t, y + hh + (t + 1) / 2 + 1, t, v },
                        { x + t + 1, y + h - t, w - 2 * t - 2, t },
                        { x, y + hh + (t + 1) / 2 + 1, t, v },
                        { x, y + t + 1, t, v },
                        { x + t + 1, y + hh - t / 2, w - 2 * t - 2, t } };
  for (int i = 0; i < 7; i++)
    for (int k = 0; k < 4; k++) box[i][k] = (int16_t)b[i][k];
}

uint8_t segMask(char ch)
{
  static const uint8_t DIGITS[] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
  if (ch >= '0' && ch <= '9') return DIGITS[ch - '0'];
  return ch == '-' ? 0x40 : 0;
}

int seg7(const DigitGeom &g, const char *s, Out &o)
{
  int cx = 0;
  for (; *s; s++) {
    if (*s == ':') {
      o.add(cx, (g.h * 3 + 5) / 10, g.t, g.t, 0, 1, RunKind::Lit);
      o.add(cx, (g.h * 65 + 50) / 100, g.t, g.t, 0, 1, RunKind::Lit);
      cx += g.t + g.gap;
      continue;
    }
    int16_t b[7][4];
    segBoxes(cx, 0, g.cell_w, g.h, g.t, b);
    uint8_t lit = segMask(*s);
    for (int i = 0; i < 7; i++) o.add(b[i][0], b[i][1], b[i][2], b[i][3], 0, 1, lit & (1 << i) ? RunKind::Lit : RunKind::Ghost);
    cx += g.cell_w + g.gap;
  }
  return cx > 0 ? cx - g.gap : 0;
}

// Row r of a block glyph as column bits (bit cols - 1 - c = column c); false: no glyph.
bool blockRow(DigitFace f, char ch, int r, uint8_t &bits)
{
  if (f == DigitFace::FlatBlock) {
    if (ch == ':') bits = (r == 1 || r == 3) ? 2 : 0;
    else if (ch == '-') bits = r == 2 ? 7 : 0;
    else if (ch >= '0' && ch <= '9') bits = FLAT[ch - '0'][r];
    else return false;
    return true;
  }
  if (ch == ' ') return false;
  const uint8_t *rows = glyphRows(f == DigitFace::ChromeBlock ? Face::Amiga : Face::C64, (uint8_t)ch);
  if (!rows) return false;
  bits = ch == '0' && r >= 2 && r <= 5 ? rows[1] : rows[r];  // the zero without its slash (as the machine digits draw it)
  return true;
}

int blocks(const DigitGeom &g, const char *s, Out &o)
{
  const bool flat = g.face == DigitFace::FlatBlock;
  const int cols = flat ? 3 : 8, rows = flat ? 5 : 7;
  int cx = 0;
  for (; *s; s++) {
    char ch = *s;
    uint8_t bits;
    int first = 0, last = cols - 1;
    if (ch == ':' && g.face != DigitFace::BasicBlock) {  // only its lit columns (the C64 keeps whole cells)
      uint8_t any = 0;
      for (int r = 0; r < rows; r++)
        if (blockRow(g.face, ch, r, bits)) any |= bits;
      first = cols;
      last = -1;
      for (int c = 0; c < cols; c++)
        if (any & (1 << (cols - 1 - c))) first = first < c ? first : c, last = c;
      if (last < 0) continue;
    }
    for (int r = 0; r < rows; r++) {
      if (!blockRow(g.face, ch, r, bits)) break;
      int y0 = r * g.h / rows, y1 = (r + 1) * g.h / rows;
      for (int c = first; c <= last; c++) {
        if (!(bits & (1 << (cols - 1 - c)))) continue;
        int e = c;
        while (e + 1 <= last && (bits & (1 << (cols - 2 - e)))) e++;
        o.add(cx + (c - first) * g.cell_w, y0, (e - c + 1) * g.cell_w, y1 - y0, r, rows, RunKind::Lit);
        c = e;
      }
    }
    cx += (last - first + 1) * g.cell_w + g.gap;
  }
  return cx > 0 ? cx - g.gap : 0;
}

}  // namespace

int digitRuns(const DigitGeom &g, const char *text, Run *out, int max, int *width)
{
  Out o = { out, max, 0 };
  int w = g.face == DigitFace::Seg7 ? seg7(g, text, o) : blocks(g, text, o);
  if (width) *width = w;
  return o.n < max ? o.n : max;
}

int digitsWidth(const DigitGeom &g, const char *text)
{
  int w = 0;
  digitRuns(g, text, nullptr, 0, &w);
  return w;
}

}  // namespace ui::fx
