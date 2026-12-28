#ifdef BOARD_TOUCH349

#include "ThemePref.h"
#include <stdint.h>
#include "../../core/Prefs.h"

namespace theme_pref {

static Prefs prefs;
static std::string cur = "vfd";
static bool nat = false;

void begin(int old_scene_pref)
{
  prefs.begin("theme", false);
  if (old_scene_pref >= 0 && !prefs.isKey("key") && !prefs.isKey("id")) {
    // before 1.1 the only theme was the pixel scenes' colors: natural, ega or vfd (EGA is now part of VFD)
    prefs.putString("key", "vfd");
    prefs.putBool("natural", old_scene_pref == 0);
  }
  if (!prefs.isKey("key") && prefs.isKey("id")) {
    // 1.1 betas kept the index of { vfd, cga, ega, c64, amiga }; CGA and EGA were folded into VFD
    static const char *const OLD[] = { "vfd", "vfd", "vfd", "c64", "amiga" };
    uint8_t id = prefs.getUChar("id", 0);
    prefs.putString("key", id < 5 ? OLD[id] : "vfd");
    prefs.remove("id");
  }
  cur = prefs.getString("key", "vfd");
  nat = prefs.getBool("natural", false);
}

const std::string &key() { return cur; }

void setKey(const char *key)
{
  cur = key;
  prefs.putString("key", key);
}

bool natural() { return nat; }

void setNatural(bool on)
{
  nat = on;
  prefs.putBool("natural", on);
}

}  // namespace theme_pref

#endif
