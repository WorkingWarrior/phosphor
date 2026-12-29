#pragma once

// The gadget's look as one setting: which ui/theme ThemeDef the screens get, which look the pixel scenes and pictures
// draw in (ui/scenes/look.h), natural scene colors on the VFD. Saved by app/settings/ThemePref.

#include <stdint.h>
#include <string>
#include "../../src/ui/theme/theme_def.h"

namespace theme {

enum Id : uint8_t { VFD, C64, AMIGA, ATARI, COUNT };  // ui::theme::Id order; saved by key, not by number

// Loads the saved theme and applies it (old_scene_pref: see theme_pref::begin).
void begin(int old_scene_pref = -1);
void set(Id id);  // apply and save
Id current();
inline const ui::theme::ThemeDef &def() { return ui::theme::def((ui::theme::Id)current()); }
Id fromName(const std::string &name);  // COUNT when unknown; accepts the key or the index

// Scenes in their natural colors instead of the theme's machine colors.
bool naturalScenes();
void setNaturalScenes(bool on);

}  // namespace theme
