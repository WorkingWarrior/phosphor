// C64-STYLE: the BASIC screen. Light blue on dark blue in a light blue border, the READY. prompt; big digits built
// from the machine font's blocks. Colors from the machine palette (legacy Theme.cpp and ClockFaces.cpp).
#include "../theme_def.h"

namespace ui::theme {

namespace {
const Rgb HOT[] = { rgb(184, 105, 98) };
// The palette by role (theme_def.h Palette): surface, ghost, faint, halo, ink, ink_dim, accent, accent_glow, plant.
constexpr Palette PAL = { rgb(53, 40, 121), rgb(80, 70, 150), rgb(68, 68, 68),
                           rgb(108, 94, 181), rgb(108, 94, 181), rgb(112, 164, 178),
                           rgb(184, 199, 111), rgb(68, 68, 68), rgb(88, 141, 67) };
// The screens' own ways (theme_def.h Looks).
const Looks LOOKS = {
  Ink::Accent,  // the BASIC green
  // clock: the BASIC screen
  { true, false, false, false, 0, 1, 0, 1, 1, 0, 0, 0, 0 },
  // timer
  { 0, Ink::Accent, true, false, Ink::Accent, Ink::Dim },
  // weather: white and light blue with a dark rim over the picture
  { false, rgb(236, 236, 236), rgb(255, 153, 0), rgb(136, 204, 255), true, false },
  { true },
  { true },
  // runner: the surface edged in the halo
  { 0xFFFFFF, 0xFFFFFF, rgb(184, 199, 111), 0xFFFFFF, PAL.surface, PAL.halo },
  // radio: the stripes under the dial, the border pulsing
  { false, 0xFFFFFF, rgb(108, 94, 181), rgb(184, 199, 111), rgb(154, 210, 132), rgb(154, 103, 89), rgb(149, 149, 149),
    rgb(108, 94, 181), rgb(108, 94, 181), rgb(154, 210, 132), 549, 80, false, false, false, true,
    0xFFFFFF, rgb(112, 164, 178), 0, false, 0xFFFFFF, 0x000000, true, true,
    RadioLook::Presets::Filled, true, rgb(108, 94, 181), rgb(154, 210, 132), rgb(108, 94, 181) },
  // blackjack: lines on the wall, framed felt and buttons
  { false, 0xFFFFFF, rgb(149, 149, 149), 0x000000, rgb(136, 57, 57), rgb(88, 141, 67), rgb(68, 117, 52), PAL.halo,
    PAL.surface, PAL.surface, BlackjackLook::Wall::Lines, rgb(68, 56, 140), nullptr, 0, BlackjackLook::Felt::Framed,
    { 0, 0, 0 }, PAL.halo, 0, 0, BlackjackLook::Buttons::Framed, PAL.halo, PAL.surface, 0xFFFFFF, PAL.halo, 0, 0, 0,
    0xFFFFFF, PAL.halo, PAL.surface, 0xFFFFFF },
};
}  // namespace

extern const ThemeDef C64_THEME;
const ThemeDef C64_THEME = {
  "c64", "C64-STYLE",
  PAL,
  TextFace::C64, false, false, false, false,
  { DigitFace::BasicBlock, nullptr, 0, HOT, 1, 0, 0, 0 },
  rgb(108, 94, 181), 6,
  rgb(108, 94, 181), rgb(0, 0, 0),
  3,  // px::Theme::C64
  &LOOKS,
};

}  // namespace ui::theme
