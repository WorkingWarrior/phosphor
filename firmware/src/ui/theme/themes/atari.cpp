// 2600-STYLE: black, chunky 3x5 block digits that change color per row like the 2600 per scanline, a warm accent, the
// VFD font without its effects. Colors from legacy Theme.cpp and ClockFaces.cpp.
#include "../theme_def.h"

namespace ui::theme {

namespace {
const Rgb ROWS[] = { rgb(236, 236, 236), rgb(164, 224, 252), rgb(144, 204, 232), rgb(124, 180, 212), rgb(104, 156, 192) };
const Rgb HOT[] = { rgb(252, 188, 148), rgb(252, 188, 148), rgb(252, 188, 148), rgb(208, 128, 92), rgb(208, 128, 92) };
}  // namespace

extern const ThemeDef ATARI_THEME;
const ThemeDef ATARI_THEME = {
  "atari", "2600-STYLE",
  { rgb(0, 0, 0), rgb(24, 26, 80), rgb(24, 26, 80), rgb(236, 236, 236), rgb(236, 236, 236), rgb(144, 144, 144),
    rgb(252, 188, 148), rgb(112, 72, 48), rgb(92, 186, 92) },
  TextFace::Vfd, false, false, false, false,
  { DigitFace::FlatBlock, ROWS, 5, HOT, 5, 4, rgb(0, 24, 124), 0 },
  0, 0,
  rgb(144, 144, 144), rgb(0, 0, 0),
  1,  // px::Theme::Ega
};

}  // namespace ui::theme
