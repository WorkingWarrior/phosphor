#include "theme_def.h"

#include <cctype>

namespace ui::theme {

extern const ThemeDef VFD_THEME, C64_THEME, AMIGA_THEME, ATARI_THEME;

namespace {
const ThemeDef *const DEFS[COUNT] = { &VFD_THEME, &C64_THEME, &AMIGA_THEME, &ATARI_THEME };
}

const ThemeDef &def(Id id) { return *DEFS[(int)id < COUNT ? (int)id : 0]; }

Id fromKey(const char *key)
{
  for (int i = 0; i < COUNT; i++) {
    const char *a = key, *b = DEFS[i]->key;
    while (*a && *b && tolower((unsigned char)*a) == *b) a++, b++;
    if (!*a && !*b) return (Id)i;
  }
  return (Id)COUNT;
}

}  // namespace ui::theme
