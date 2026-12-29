#ifdef BOARD_TOUCH349

#include "Theme.h"
#include <ctype.h>
#include <stdlib.h>
#include "../../src/app/settings/ThemePref.h"
#include "../../src/ui/scenes/look.h"

namespace theme {

static Id cur = VFD;

static void apply() { scenes::setLook((ui::theme::Id)cur, theme_pref::natural()); }

void begin(int old_scene_pref)
{
  theme_pref::begin(old_scene_pref);
  Id id = fromName(theme_pref::key());
  cur = id < COUNT ? id : VFD;
  apply();
}

void set(Id id)
{
  if (id >= COUNT) return;
  cur = id;
  theme_pref::setKey(ui::theme::def((ui::theme::Id)id).key);  // by name, so the list can change without moving anyone's choice
  apply();
}

Id current() { return cur; }

Id fromName(const std::string &name)
{
  ui::theme::Id id = ui::theme::fromKey(name.c_str());  // case-insensitive
  if ((int)id < COUNT) return (Id)id;
  if (name.length() && isdigit((unsigned char)name[0]) && atol(name.c_str()) < COUNT) return (Id)atol(name.c_str());
  return COUNT;
}

bool naturalScenes() { return theme_pref::natural(); }
void setNaturalScenes(bool on)
{
  theme_pref::setNatural(on);
  apply();
}

}  // namespace theme

#endif
