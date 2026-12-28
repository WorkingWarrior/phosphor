// 2600-STYLE: black, chunky 3x5 block digits that change color per row like the 2600 per scanline, a warm accent, the
// VFD font without its effects. Colors from legacy Theme.cpp and ClockFaces.cpp.
#include "../theme_def.h"

namespace ui::theme {

namespace {
const Rgb ROWS[] = { rgb(236, 236, 236), rgb(164, 224, 252), rgb(144, 204, 232), rgb(124, 180, 212), rgb(104, 156, 192) };
const Rgb HOT[] = { rgb(252, 188, 148), rgb(252, 188, 148), rgb(252, 188, 148), rgb(208, 128, 92), rgb(208, 128, 92) };
// The screens' own ways (theme_def.h Looks).
const Looks LOOKS = {
  Ink::Ink,
  // clock: the column on dark glass, everything on the 2600's 4x2 pixel grid
  { false, false, false, false, 160, 2, 0, 4, 2, 8, 4, 0, 0 },
  // timer: dark glass under the column
  { 160, Ink::Ink, true, false, Ink::Ink, Ink::Dim },
  // weather: the lines on a black strip, no rim
  { false, rgb(236, 236, 236), rgb(252, 188, 148), rgb(252, 188, 148), false, true },
  { false },
  { true },
  { 0xFFFFFF, rgb(236, 236, 236), rgb(252, 188, 116), 0xFFFFFF, 0x000000, rgb(160, 160, 200) },
};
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
  &LOOKS,
};

}  // namespace ui::theme
