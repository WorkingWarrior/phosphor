#pragma once

// The chosen theme as it is saved: NVS namespace "theme", key "key" (the theme's key, e.g. "c64", so the list can
// change without moving anyone's choice) and "natural" (the VFD's scenes in their natural colors). What the keys mean
// is the UI's (ui/theme); this keeps them and migrates the older formats once.

#include <string>

namespace theme_pref {

// Loads the saved choice. old_scene_pref is the value of the pre-1.1 "theme" key of the "gadget" namespace (0 natural,
// 1 ega, 2 vfd), or -1 when there is none; it is migrated once.
void begin(int old_scene_pref = -1);
const std::string &key();  // as saved ("vfd" when nothing is); may name a theme that no longer exists
void setKey(const char *key);
bool natural();
void setNatural(bool on);

}  // namespace theme_pref
