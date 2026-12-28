#include "gallery.h"

#include "sdkconfig.h"

#if CONFIG_PHOSPHOR_UI_GALLERY

#include "../fx/digits.h"
#include "../fx/dot_label.h"
#include "../theme/styles.h"

namespace ui::screens {

using theme::DigitFace;
using theme::Ink;

// A static screen: built once for the theme, rebuilt by the theme switch like any other screen.
lv_obj_t *galleryCreate(lv_obj_t *parent)
{
  const theme::ThemeDef &t = theme::current();
  lv_obj_t *root = lv_obj_create(parent);
  lv_obj_remove_style_all(root);
  lv_obj_add_style(root, &theme::styles().surface, 0);
  lv_obj_set_size(root, lv_pct(100), lv_pct(100));
  lv_obj_set_scrollable(root, false);
  lv_obj_set_clickable(root, false);

  // The four digit faces, small, in this theme's ramps.
  const fx::DigitGeom faces[] = {
    { DigitFace::Seg7, 20, 32, 4, 4 },
    { DigitFace::ChromeBlock, 4, 30, 0, 1 },
    { DigitFace::FlatBlock, 6, 30, 0, 3 },
    { DigitFace::BasicBlock, 4, 32, 0, 0 },
  };
  int x = 8;
  for (const fx::DigitGeom &g : faces) {
    int w = fx::digitsWidth(g, "12:34");
    fx::DigitsLook dl = { g, &t, false, true };
    lv_obj_t *d = fx::digits(root, dl);
    lv_obj_set_pos(d, x, 8);
    lv_obj_set_size(d, w, g.h);
    fx::digitsSet(d, "12:34", g.face == t.digits.face);  // the theme's own face in its hot colors
    x += w + 16;
  }

  // The text inks at two pitches, in the theme's face.
  const struct { Ink ink; const char *name; } inks[] = {
    { Ink::Ink, "INK" }, { Ink::Dim, "DIM" }, { Ink::Accent, "ACCENT" }, { Ink::Ghost, "GHOST" } };
  for (int p = 2; p <= 3; p++) {
    x = 8;
    for (const auto &i : inks) {
      fx::DotLook look = theme::textLook(t, i.ink, p, 0, i.ink == Ink::Ghost);
      lv_obj_t *l = fx::dotLabel(root, look, i.name);
      lv_obj_set_pos(l, x, p == 2 ? 52 : 80);
      x += fx::dotTextWidth(look, i.name) + 24;
    }
  }
  return root;
}

}  // namespace ui::screens

#endif  // CONFIG_PHOSPHOR_UI_GALLERY
