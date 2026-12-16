#include "glyphs.h"

#include "glyphs_machine.h"
#include "glyphs_vfd.h"

namespace ui::fx {

namespace {

const GlyphSet SETS[] = { { 5, 7, 6, 0 }, { 8, 8, 8, 0 }, { 8, 8, 8, 0 } };
const uint8_t BLANK[8] = {};
const uint8_t FULL_VFD[8] = { 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0 };
const uint8_t FULL_8[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

const uint8_t *rowsOf(Face f, uint32_t cp)
{
  switch (f) {
    case Face::Vfd:
      for (const VfdGlyph &g : VFD_GLYPHS) {
        if (g.cp == cp) return g.rows;
      }
      return nullptr;
    case Face::C64: return theme_fonts::c64_rows(cp);
    case Face::Amiga: return theme_fonts::amiga_rows(cp);
  }
  return nullptr;
}

// The VFD mapping (it was vfd::resolve in the legacy kit): upper case, Turkish and Polish accents as dots, other accents
// dropped, typographic punctuation to ASCII.
Glyph vfdMap(uint32_t cp, uint32_t &base)
{
  if (cp >= 'a' && cp <= 'z') cp -= 32;
  uint8_t top = 0, bot = 0;
  switch (cp) {
    case 0x11E: case 0x11F: base = 'G'; top = 0x0E; break;  // Ğ ğ
    case 0xDC: case 0xFC: base = 'U'; top = 0x0A; break;    // Ü ü
    case 0xD6: case 0xF6: base = 'O'; top = 0x0A; break;    // Ö ö
    case 0x130: base = 'I'; top = 0x04; break;              // İ
    case 0x131: base = 'I'; break;                          // ı
    case 0x15E: case 0x15F: base = 'S'; bot = 0x04; break;  // Ş ş
    case 0xC7: case 0xE7: base = 'C'; bot = 0x04; break;    // Ç ç
    case 0x104: case 0x105: base = 'A'; bot = 0x01; break;  // Ą ą: the ogonek is a dot below on the right
    case 0x118: case 0x119: base = 'E'; bot = 0x01; break;  // Ę ę
    case 0x106: case 0x107: base = 'C'; top = 0x02; break;  // Ć ć: the acute is a dot above on the right
    case 0x143: case 0x144: base = 'N'; top = 0x02; break;  // Ń ń
    case 0xD3: case 0xF3: base = 'O'; top = 0x02; break;    // Ó ó
    case 0x15A: case 0x15B: base = 'S'; top = 0x02; break;  // Ś ś
    case 0x179: case 0x17A: base = 'Z'; top = 0x02; break;  // Ź ź
    case 0x17B: case 0x17C: base = 'Z'; top = 0x04; break;  // Ż ż: the dot above, in the middle
    case 0x141: case 0x142: base = 'L'; top = 0x10; break;  // Ł ł: a dot above on the left stands for the stroke
    case 0x2018: case 0x2019: case 0x60: case 0xB4: base = '\''; break;
    case 0x201C: case 0x201D: base = '"'; break;
    case 0x2013: case 0x2014: base = '-'; break;
    case 0x2026: base = '.'; break;
    case 0x2022: base = 0xB7; break;
    case 0xDF: base = 'S'; break;
    default:
      if (cp >= 0xC0 && cp <= 0xFF) {
        static const char LATIN1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsAAAAAAACEEEEIIIIDNOOOOO/OUUUUYTY";
        base = (uint8_t)LATIN1[cp - 0xC0];
      } else {
        base = cp;
      }
  }
  return { nullptr, top, bot };
}

}  // namespace

const GlyphSet &glyphSet(Face f) { return SETS[(int)f]; }

const uint8_t *glyphRows(Face f, uint32_t cp) { return rowsOf(f, cp); }

Glyph resolve(Face f, uint32_t cp)
{
  if (cp == GHOST_CP) return { f == Face::Vfd ? FULL_VFD : FULL_8, 0, 0 };
  if (cp == ' ') return { BLANK, 0, 0 };
  if (f != Face::Vfd) {
    if (const uint8_t *r = rowsOf(f, cp)) return { r, 0, 0 };
  }
  uint32_t base = cp;
  Glyph g = vfdMap(cp, base);
  g.rows = rowsOf(f, base);
  if (!g.rows && f != Face::Vfd && base >= 'A' && base <= 'Z') g.rows = rowsOf(f, base + 32);
  if (!g.rows) {
    g = { rowsOf(f, '?'), 0, 0 };
    if (!g.rows) g.rows = BLANK;
  }
  return g;
}

uint32_t nextCodepoint(const char *&s)
{
  uint8_t c = (uint8_t)*s++;
  if (c < 0x80) return c;
  int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
  uint32_t cp = c & (0x3F >> extra);
  for (int i = 0; i < extra; i++) {
    uint8_t n = (uint8_t)*s;
    if ((n & 0xC0) != 0x80) return '?';
    cp = (cp << 6) | (n & 0x3F);
    s++;
  }
  return cp;
}

int glyphCount(const char *s)
{
  int n = 0;
  while (*s) {
    nextCodepoint(s);
    n++;
  }
  return n;
}

}  // namespace ui::fx
