// VFD: a vacuum fluorescent display (design/retro/mockups.html, direction A). Near-black glass, unlit ghost segments and
// dots, cyan ink with a one-pixel glow, synthwave magenta for what matters. Values from the legacy kit (Vfd.cpp).
#include "../theme_def.h"

namespace ui::theme {

namespace {
// The screens' own ways (theme_def.h Looks).
const Looks LOOKS = {
  Ink::Ink,
  // clock: the column in segments with the faint marks; the seconds a glowing dot
  { false, true, true, false, 0, 1, 0, 1, 1, 8, 8, 12, from565(0x6888) },
  // timer
  { 0, Ink::Accent, false, false, Ink::Dim, Ink::Ghost },
  // weather: the dot-matrix sky
  { true, 0, 0, 0, false, false },
  { false },
  { false },
  // runner: the palette's ink, ink_dim, accent, ink; the surface edged in ink_dim
  { from565(0x77BC), from565(0x44B1), from565(0xFA16), from565(0x77BC), from565(0x0041), from565(0x44B1) },
};
}  // namespace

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
  &LOOKS,
};

}  // namespace ui::theme
