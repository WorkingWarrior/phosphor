#pragma once
// Dot-matrix glyphs of the theme text faces (architecture/gui-lvgl/02-target-architecture.md 6.1): the VFD 5x7 font and
// the two 8x8 machine fonts, and how a code point maps onto them. Pure C++ (host-tested); ui/fx/dot_font turns them
// into LVGL fonts.
#include <cstdint>

namespace ui::fx {

enum class Face : uint8_t { Vfd, C64, Amiga };

// Cells of w x h font pixels, advancing adv per glyph. A row is one byte, bit (w - 1 - col) lit = column col. Accents
// are dots above (two rows up) and below (one row down) the base letter, from 5-wide masks shifted right by accent_dx.
struct GlyphSet {
  uint8_t w, h, adv, accent_dx;
};
const GlyphSet &glyphSet(Face f);

// A code point resolved onto a face: the base glyph's rows (h bytes, never null) and its accent dot masks.
struct Glyph {
  const uint8_t *rows;
  uint8_t top, bot;
};
// The VFD face is upper case only and synthesizes Turkish and Polish accents as dots. The machine faces have their own
// lower case and Turkish letters; what they lack (Polish) is resolved the VFD way. Unknown: '?'. GHOST_CP: every cell
// lit (the unlit cells of a VFD text, drawn in the ghost color).
constexpr uint32_t GHOST_CP = 0x2588;
Glyph resolve(Face f, uint32_t cp);

// The face's own glyph for exactly cp, or nullptr.
const uint8_t *glyphRows(Face f, uint32_t cp);

// The next UTF-8 code point of s ('?' for a broken sequence); s moves past it.
uint32_t nextCodepoint(const char *&s);
int glyphCount(const char *s);

}  // namespace ui::fx
