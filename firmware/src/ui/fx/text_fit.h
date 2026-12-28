#pragma once
// Fitting a text into a box in the dot faces (batch 3e: the message page's auto-fit, the setup page's steps): word
// wrap at the largest pitch that fits. Pure arithmetic on the faces' advance and line height, so it runs in host tests.
#include <string>
#include <vector>

#include "glyphs.h"

namespace ui::fx {

struct TextFit {
  int p = 0;                       // the pitch chosen
  std::vector<std::string> lines;  // the wrapped lines
  bool cut = false;                // even at min_p the text did not fit: the lines that do
};

// Wraps text at spaces (a '\n' starts a new line; a word wider than the box is broken between letters) into lines at
// most room_w px wide, at the largest pitch from max_p down to min_p whose lines fit room_h px (each line
// dotLineHeight high). At min_p a text that is still too long keeps the lines that fit and sets cut.
TextFit fitText(Face face, const char *text, int room_w, int room_h, int max_p, int min_p);

// Wraps at one pitch; no line limit.
std::vector<std::string> wrapText(Face face, int p, const char *text, int room_w);

}  // namespace ui::fx
