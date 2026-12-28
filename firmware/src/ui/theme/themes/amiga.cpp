// AMIGA-STYLE: Workbench blue, white text with a black drop shadow, orange for what matters, chrome digits with a
// purple shadow over the machine's art, raised panels. Colors from legacy Theme.cpp and ClockFaces.cpp.
#include "../theme_def.h"

namespace ui::theme {

namespace {
// The chrome bands top to bottom (legacy MachineDigits chrome()).
const Rgb CHROME[] = { rgb(255, 255, 255), rgb(255, 255, 238), rgb(255, 238, 204), rgb(255, 221, 153),
                       rgb(255, 187, 102), rgb(170, 68, 68),   rgb(238, 119, 119), rgb(221, 85, 136),
                       rgb(204, 85, 153),  rgb(170, 68, 153),  rgb(136, 51, 136),  rgb(119, 51, 136) };
const Rgb HOT[] = { rgb(255, 153, 0) };
// The blackjack wall's copper sky: deep red through orange to blue (legacy GameBlackjack.cpp).
const Rgb COPPER[] = { rgb(68, 0, 68),     rgb(119, 0, 68),    rgb(170, 34, 34),
                       rgb(221, 85, 0),    rgb(255, 136, 0),   rgb(255, 187, 68),
                       rgb(255, 221, 136), rgb(136, 187, 221), rgb(68, 136, 204) };
// The palette by role (theme_def.h Palette): surface, ghost, faint, halo, ink, ink_dim, accent, accent_glow, plant.
constexpr Palette PAL = { rgb(0, 85, 170), rgb(0, 68, 136), rgb(0, 68, 136),
                           rgb(255, 255, 255), rgb(255, 255, 255), rgb(153, 153, 170),
                           rgb(255, 153, 0), rgb(119, 68, 34), rgb(102, 204, 68) };
// The screens' own ways (theme_def.h Looks).
const Looks LOOKS = {
  Ink::Ink,
  // clock: the column on a Workbench panel; the seconds a dot over a black square
  { false, false, false, true, 0, 1, -2, 1, 1, 6, 6, 8, rgb(0, 0, 0) },
  // timer: Workbench buttons
  { 0, Ink::Ink, true, true, Ink::Ink, Ink::Dim },
  // weather: white and light blue with a dark rim over the picture
  { false, rgb(236, 236, 236), rgb(255, 153, 0), rgb(136, 204, 255), true, false },
  { false },
  { true },
  { 0xFFFFFF, 0xFFFFFF, rgb(255, 136, 0), 0xFFFFFF, rgb(0, 0, 34), 0xFFFFFF },
  // radio: Workbench panels, the tracker for a dial
  { false, 0xFFFFFF, rgb(153, 153, 170), rgb(255, 153, 0), rgb(154, 210, 132), rgb(255, 153, 0), 0xFFFFFF,
    rgb(255, 153, 0), 0xFFFFFF, 0xFFFFFF, 549, 74, true, true, true, false,
    0xFFFFFF, rgb(112, 164, 178), 0, false, 0xFFFFFF, 0x000000, true, false,
    RadioLook::Presets::Raised, false, 0, rgb(255, 153, 0), 0xFFFFFF },
  // blackjack: a copper sky, shaded felt, raised buttons
  { false, 0xFFFFFF, rgb(0, 0, 34), rgb(0, 0, 34), rgb(221, 68, 0), rgb(0, 102, 68), rgb(0, 85, 68), rgb(0, 68, 136),
    rgb(255, 136, 0), rgb(0, 85, 170), BlackjackLook::Wall::Ramp, 0, COPPER, 9, BlackjackLook::Felt::Shaded,
    { rgb(0, 119, 85), rgb(0, 110, 77), rgb(0, 94, 68) }, 0, 0, rgb(0, 0, 34), BlackjackLook::Buttons::Raised,
    rgb(153, 153, 170), rgb(0, 68, 136), rgb(0, 0, 34), rgb(100, 140, 190), 0, 0, 0, 0xFFFFFF, rgb(0, 0, 34),
    rgb(0, 0, 34), 0xFFFFFF },
};
}  // namespace

extern const ThemeDef AMIGA_THEME;
const ThemeDef AMIGA_THEME = {
  "amiga", "AMIGA-STYLE",
  PAL,
  TextFace::Amiga, false, false, false, true,
  { DigitFace::ChromeBlock, CHROME, 12, HOT, 1, 6, rgb(17, 0, 34), 2 },
  0, 0,
  rgb(153, 153, 170), rgb(0, 0, 0),
  5,  // px::Theme::Amiga
  &LOOKS,
};

}  // namespace ui::theme
