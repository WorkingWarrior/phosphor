#pragma once

// The gadget's look as one setting: palette and VFD effects of what the legacy scenes and pictures draw (Surface.h,
// ui/fx/canvas), and the color mode of the pixel scenes (Px.h), so every page looks as if it ran on that machine.
// Stored in NVS namespace "theme".

#include <stdint.h>
#include <string>
#include "Px.h"
#include "../../../ui/fx/canvas.h"

namespace theme {

enum Id : uint8_t { VFD, C64, AMIGA, ATARI, COUNT };  // saved by key, not by number

struct Palette {
  uint16_t bg, ghost, faint, halo, lit, dim, hot, hoth, kelp;
};

struct Def {
  const char *key;   // HTTP / settings name
  const char *name;  // shown on the device
  Palette pal;
  ui::fx::Effects effects;  // text always in the VFD face
  px::Theme scenes;  // scene colors when "natural scenes" is off
  uint16_t border;   // frame color drawn around every page, 0 = none
  uint8_t border_w;  // its width in px
};

// Loads the saved theme and applies it. old_scene_pref is the value of the pre-1.1 "theme" key of the "gadget"
// namespace (0 natural, 1 ega, 2 vfd), or -1 when there is none; it is migrated once.
void begin(int old_scene_pref = -1);
void set(Id id);  // apply and save
Id current();
const Def &def(Id id);
inline const Def &def() { return def(current()); }
Id fromName(const std::string &name);  // COUNT when unknown; accepts the key or the index

// Scenes in their natural colors instead of the theme's machine colors.
bool naturalScenes();
void setNaturalScenes(bool on);


}  // namespace theme
