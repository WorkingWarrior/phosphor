// VFD: a vacuum fluorescent display (design/retro/mockups.html, direction A). Near-black glass, unlit ghost segments and
// dots, cyan ink with a one-pixel glow, synthwave magenta for what matters. Values from the legacy kit (Vfd.cpp).
#include "../theme_def.h"

namespace ui::theme {

extern const ThemeDef VFD_THEME;
const ThemeDef VFD_THEME = {
  "vfd", "VFD",
  { from565(0x0041), from565(0x0904), from565(0x0082), from565(0x0248), from565(0x77BC), from565(0x44B1),
    from565(0xFA16), from565(0x6888), from565(0x4D72) },
  TextFace::Vfd, true, true, true, false,
  { DigitFace::Seg7, nullptr, 0, nullptr, 0, 0, 0, 0 },
  0, 0,
  from565(0x44B1), from565(0x0904),
  2,  // px::Theme::Vfd
};

}  // namespace ui::theme
