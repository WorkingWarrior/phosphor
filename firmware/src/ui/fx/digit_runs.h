#pragma once
// Where the lit parts of clock digits go, for the four digit faces (ui/theme/theme_def.h DigitFace). Pure C++
// (host-tested); ui/fx/digits draws the runs. This one geometry replaces the legacy faces' own copies (vfd::seg,
// ClockFaces bigTime / atariTime / MachineBlockText, MachineDigits, MachineTemperature).
#include <cstdint>

#include "../theme/theme_def.h"

namespace ui::fx {

// Seg7: a digit is cell_w x h, segments t thick, digits gap apart. Block faces: a digit is a grid of glyph cells
// (8 x 7 of the machine font, or 3 x 5 for FlatBlock), each cell_w wide and h / rows high, digits gap apart; ':' takes
// only its lit columns (BasicBlock: the whole cell, as the C64 prints it).
struct DigitGeom {
  theme::DigitFace face;
  int16_t cell_w, h, t, gap;
};

enum class RunKind : uint8_t { Ghost, Lit };

// A rectangle relative to the text's top left. Block faces: row of rows, for the color ramp. Seg7: kind; round ends.
struct Run {
  int16_t x, y, w, h;
  uint8_t row, rows;
  RunKind kind;
};

// Fills up to max runs for text ('0'-'9', ':', '-', ' '), returns how many; *width: the text's width.
int digitRuns(const DigitGeom &g, const char *text, Run *out, int max, int *width);
// Width alone.
int digitsWidth(const DigitGeom &g, const char *text);

}  // namespace ui::fx
