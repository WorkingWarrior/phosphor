#include "dot_font.h"

#include "dot_raster.h"

namespace ui::fx {

namespace {

// Fonts in use at once: the faces (3) x the pitches the layouts use (1..5) x plain / glow. A new spec past this
// many returns nullptr (a layout bug, not a runtime condition).
constexpr int MAX_FONTS = 32;

struct DotFont {
  lv_font_t font;
  Face face;
  DotSpec spec;
};
DotFont *fonts_[MAX_FONTS] = {};

bool glyphDsc(const lv_font_t *font, lv_font_glyph_dsc_t *dsc, uint32_t letter, uint32_t)
{
  if (letter < 0x20) return false;
  const DotFont *f = (const DotFont *)font->dsc;
  DotMetrics m = dotMetrics(glyphSet(f->face), f->spec);
  dsc->resolved_font = font;
  dsc->adv_w = m.adv;
  dsc->box_w = m.box_w;
  dsc->box_h = m.box_h;
  dsc->ofs_x = m.ofs_x;
  // LVGL puts the box at line top + (line_height - base_line) - box_h - ofs_y; base_line is 0
  dsc->ofs_y = font->line_height - m.box_h - m.ofs_y;
  dsc->stride = 0;
  dsc->format = LV_FONT_GLYPH_FORMAT_A8;
  dsc->is_placeholder = 0;
  dsc->gid.index = letter;
  return true;
}

const void *glyphBitmap(lv_font_glyph_dsc_t *dsc, lv_draw_buf_t *buf)
{
  if (!buf || !dsc->resolved_font) return nullptr;
  const DotFont *f = (const DotFont *)dsc->resolved_font->dsc;
  rasterize(glyphSet(f->face), resolve(f->face, dsc->gid.index), f->spec, buf->data, buf->header.stride);
  return buf;
}

}  // namespace

const lv_font_t *dotFont(Face face, int p, int d, int grow)
{
  DotSpec spec = { (uint8_t)p, (uint8_t)(d > 0 && d < p ? d : p), (uint8_t)grow };
  for (DotFont *f : fonts_) {
    if (!f) break;
    if (f->face == face && f->spec.p == spec.p && f->spec.d == spec.d && f->spec.grow == spec.grow) return &f->font;
  }
  for (DotFont *&slot : fonts_) {
    if (slot) continue;
    slot = (DotFont *)lv_malloc_zeroed(sizeof(DotFont));
    if (!slot) return nullptr;
    slot->face = face;
    slot->spec = spec;
    slot->font.dsc = slot;
    slot->font.get_glyph_dsc = glyphDsc;
    slot->font.get_glyph_bitmap = glyphBitmap;
    slot->font.line_height = dotMetrics(glyphSet(face), spec).line_h;
    slot->font.base_line = 0;
    slot->font.underline_position = -1;
    slot->font.underline_thickness = (int8_t)p;
    return &slot->font;
  }
  LV_LOG_WARN("dot fonts: more than %d in use", MAX_FONTS);
  return nullptr;
}

int dotLineHeight(Face face, int p) { return (glyphSet(face).h + 4) * p; }

int dotAdvance(Face face, int p, int n) { return glyphSet(face).adv * p * n; }

}  // namespace ui::fx
