#pragma once

// The theme as the pixel scenes and the legacy pictures see it: the machine (the C64, Amiga and 2600 looks draw their
// own art), the palette roles in RGB565 and the VFD effects of their text; and the pixel scenes' color mode (Px.h),
// natural colors only on the VFD.

#include <stdint.h>
#include "../fx/canvas.h"
#include "../theme/theme_def.h"  // the theme ids

namespace scenes {

enum Machine : uint8_t { VFD, C64, AMIGA, ATARI };  // ui::theme::Id order

struct Palette {
  uint16_t bg, ghost, faint, halo, lit, dim, hot, hoth, kelp;
};

struct Look {
  Machine id;
  Palette pal;
  ui::fx::Effects effects;
};

// Call when the theme or the natural-colors choice changes (cheap when nothing changed).
void setLook(ui::theme::Id id, bool natural);
const Look &look();

}  // namespace scenes
