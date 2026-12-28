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
}  // namespace

extern const ThemeDef AMIGA_THEME;
const ThemeDef AMIGA_THEME = {
  "amiga", "AMIGA-STYLE",
  { rgb(0, 85, 170), rgb(0, 68, 136), rgb(0, 68, 136), rgb(255, 255, 255), rgb(255, 255, 255), rgb(153, 153, 170),
    rgb(255, 153, 0), rgb(119, 68, 34), rgb(102, 204, 68) },
  TextFace::Amiga, false, false, false, true,
  { DigitFace::ChromeBlock, CHROME, 12, HOT, 1, 6, rgb(17, 0, 34), 2 },
  0, 0,
  rgb(153, 153, 170), rgb(0, 0, 0),
  5,  // px::Theme::Amiga
};

}  // namespace ui::theme
