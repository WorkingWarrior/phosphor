#pragma once
// The theme as LVGL styles (architecture/gui-lvgl/02-target-architecture.md 4.9 and 5.5), and the theme's text looks
// for ui/fx/dot_label. Two style sets: a switch builds the new theme into the idle set and makes it current; the old
// one is reset once no object uses it (ui/screens deletes them first). LVGL's task only.
#include "lvgl.h"
#include "theme_def.h"
#include "../fx/dot_label.h"

namespace ui::theme {

struct Styles {
  lv_style_t surface;  // a screen's ground: the glass, opaque
  lv_style_t frame;    // the theme's border around the strip (transparent inside); empty without one
  lv_style_t scrim;    // an overlay's ground: the surface over the picture, mostly opaque
  lv_style_t panel;    // a box on the screen: the surface with a panel edge
  lv_style_t meter_on, meter_off;  // a level meter's lit and unlit segments
};

// The current theme and its styles (VFD until the first apply).
const ThemeDef &current();
Id currentId();
const Styles &styles();
// Builds the theme's styles into the idle set and makes them current, then resets the set it replaced. Call with no
// object left that uses the current set (02 5.5: the screen and overlays are deleted first).
void apply(Id id);
void apply(const ThemeDef &t);  // the same, for one of the themes def() gives

enum class Ink : uint8_t { Ink, Dim, Accent, Ghost };
// The theme's text in a role at pitch p (d: the VFD dot size, 0 = p). ghost: also the unlit cells (VFD only).
fx::DotLook textLook(const ThemeDef &t, Ink ink, int p, int d = 0, bool ghost = false);
lv_color_t inkColor(const ThemeDef &t, Ink ink);

}  // namespace ui::theme
