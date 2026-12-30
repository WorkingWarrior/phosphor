#include "look.h"
#include "px.h"

namespace scenes {

using px::rgb;

// The scenes' palettes per role (look.h): bg, ghost, faint, halo, lit, dim, hot, hoth, kelp, the legacy pages' own (the
// native screens' ThemeDef palettes were tuned apart from these). The retro ones take their colors from the machine's
// own palette; values from design/themes (mockups).
struct Def {
  Palette pal;
  ui::fx::Effects effects;
  px::Theme px;  // the pixel scenes' colors when "natural scenes" is off
};
static const ui::fx::Effects VFD_FX = { true, true, true };
static const ui::fx::Effects FLAT = { false, false, false };
static const Def DEFS[] = {
  { { 0x0041, 0x0904, 0x0082, 0x0248, 0x77BC, 0x44B1, 0xFA16, 0x6888, 0x4D72 }, VFD_FX, px::Theme::Vfd },
  { { rgb(53, 40, 121), rgb(68, 68, 68), rgb(68, 68, 68), rgb(108, 94, 181), rgb(255, 255, 255), rgb(149, 149, 149),
      rgb(184, 199, 111), rgb(184, 199, 111), rgb(88, 141, 67) },
    FLAT, px::Theme::C64 },
  { { rgb(0, 85, 170), rgb(0, 68, 136), rgb(0, 68, 136), rgb(255, 255, 255), rgb(255, 255, 255), rgb(0, 0, 34),
      rgb(255, 136, 0), rgb(255, 136, 0), rgb(255, 136, 0) },
    FLAT, px::Theme::Amiga },
  { { rgb(0, 0, 0), rgb(24, 26, 80), rgb(24, 26, 80), rgb(236, 236, 236), rgb(236, 236, 236), rgb(160, 160, 200),
      rgb(252, 188, 116), rgb(252, 188, 116), rgb(92, 186, 92) },
    FLAT, px::Theme::Ega },
};

static Look cur = { VFD, DEFS[VFD].pal, DEFS[VFD].effects };
static bool ready = false, cur_natural = false;

void setLook(ui::theme::Id id, bool natural)
{
  Machine m = (unsigned)id <= ATARI ? (Machine)id : VFD;
  if (ready && cur.id == m && cur_natural == natural) return;
  const Def &d = DEFS[m];
  cur = { m, d.pal, d.effects };
  px::setTheme(natural && m == VFD ? px::Theme::Natural : d.px);
  cur_natural = natural;
  ready = true;
}

const Look &look() { return cur; }

}  // namespace scenes
