#pragma once
// A theme is data only (architecture/gui-lvgl/02-target-architecture.md 4.9 and 6.3): colors by role, the text and
// digit faces, the VFD effects, the border, and where each screen puts its parts. Screens and components read it;
// none of them asks which theme is on. Pure C++ (no LVGL): the table is host-tested (firmware/test/theme_host_test.cpp).
#include <cstdint>

namespace ui::theme {

// The order is the settings' list and the persisted index of old firmware (Theme.h).
enum class Id : uint8_t { Vfd, C64, Amiga, Atari };
constexpr int COUNT = 4;

using Rgb = uint32_t;  // 0xRRGGBB
constexpr Rgb rgb(int r, int g, int b) { return (Rgb)((r << 16) | (g << 8) | b); }
// From the legacy kit's RGB565 values, bits replicated, so LVGL's RGB565 output gives the same value back.
constexpr Rgb from565(uint16_t c)
{
  return rgb(((c >> 11) << 3) | (c >> 13), (((c >> 5) & 63) << 2) | ((c >> 9) & 3), ((c & 31) << 3) | ((c >> 2) & 7));
}

struct Palette {
  Rgb surface;      // the glass / screen
  Rgb ghost;        // unlit segments and dots, inactive labels
  Rgb faint;        // unlit dots of a dot matrix (the weather sky)
  Rgb halo;         // the glow around ink
  Rgb ink;          // main text
  Rgb ink_dim;      // secondary text
  Rgb accent;       // what matters (alarm, live, the needle)
  Rgb accent_glow;  // the glow around the accent; the accent switched off where a face shows it unlit
  Rgb plant;        // the scenes' greens
};

enum class TextFace : uint8_t { Vfd, C64, Amiga };  // ui/fx/glyphs.h Face

// The clock and timer digits (ui/fx/digits.h): VFD seven segments; the Amiga's chrome letters from its font; the C64's
// big block letters from its font; the 2600's 3x5 blocks.
enum class DigitFace : uint8_t { Seg7, ChromeBlock, BasicBlock, FlatBlock };

struct DigitStyle {
  DigitFace face;
  const Rgb *ramp;   // colors top to bottom across a digit's height (block faces); nullptr: ink
  uint8_t ramp_n;
  const Rgb *hot;    // the same while the digits are the accent (a running timer, a ringing alarm); nullptr: accent
  uint8_t hot_n;
  int8_t shadow_dx;  // drop shadow offset (both axes), 0: none
  Rgb shadow;
  uint8_t outline;   // a dark rim around block cells, px
};

// Where a screen puts something: a box in the 640x172 strip. w == 0: the theme leaves it out.
struct Slot {
  int16_t x, y, w, h;
  constexpr bool on() const { return w > 0 && h > 0; }
};

// A text role (styles.h textLook/inkColor): the palette's ink, ink_dim, accent, ghost.
enum class Ink : uint8_t { Ink, Dim, Accent, Ghost };

// What a screen does differently per theme, as data (02 4.9): each screen reads its part, never which theme is on.
// Colors here are the ones a screen uses outside the palette's roles (the legacy pages' own colors).

struct ClockLook {
  bool basic;                 // the C64's BASIC screen (block digits centered, the lines under them) instead of a column
  bool marks;                 // the faint marks at the empty second stops
  bool segments;              // the column in the VFD's way: the alarm time in segments, a thin battery, lit glow
  bool column_panel;          // the column on a raised panel (the Workbench bevel)
  uint8_t column_shade;       // the column on dark glass over the scene, this opaque (0: none)
  uint8_t rule_h;             // the rule under the date, px
  int8_t ringing_space;       // letter spacing of the alarm label while it rings
  uint8_t grid_x, grid_y;     // the battery fill's width and the seconds dot snap to this pixel grid
  uint8_t sec_w, sec_h;       // the seconds dot
  uint8_t sec_glow;           // a square under the dot, this wide (0: none), in sec_glow_c
  Rgb sec_glow_c;
};

struct TimerLook {
  uint8_t column_shade;       // dark glass under the column (0: none)
  Ink bar;                    // the progress bar's indicator
  bool button_strip;          // the buttons on a black strip inside the border
  bool raised_buttons;        // the buttons as raised panels; else a 1 px border in button_border (reset: reset_border)
  Ink button_border, reset_border;
};

struct WeatherLook {
  bool dot_sky;               // the sky as a dot matrix and the texts in the palette's inks; else over the picture in:
  Rgb ink, accent, second;
  bool rim;                   // a dark rim round the texts and rings, so they read on a light picture
  bool strip;                 // the lines on a black strip at the bottom
};

struct MenuLook {
  bool tile_halo;             // the tiles in the halo color (else the ghost)
};

struct SceneLook {
  bool corner_rim;            // the corner text with a black rim (busy pictures)
};

struct RunnerLook {
  Rgb score, dim, hot, lit, fill, edge;  // the score, the secondary lines, the accent, the titles, the panel and its edge
};

struct Looks {
  Ink bright;                 // the text a theme shows bright (titles, running): its ink, the C64's accent
  ClockLook clock;
  TimerLook timer;
  WeatherLook weather;
  MenuLook menu;
  SceneLook scene;
  RunnerLook runner;
};

struct ThemeDef {
  const char *key;   // persisted (NVS theme/key) and in /cmd theme: never renamed
  const char *name;  // shown in the settings list
  Palette pal;
  TextFace text;
  bool ghosts, glow, dots;  // the VFD effects: unlit cells, glow, text as separate dots
  bool text_shadow;         // a drop shadow under text (+2, +2, black): the Amiga's Workbench look
  DigitStyle digits;
  Rgb border;               // a frame around the whole strip, border_w px wide (0: none)
  uint8_t border_w;
  Rgb panel_hi, panel_lo;   // a raised panel's lit and shaded edges (overlays, the Amiga's info panel)
  uint8_t scenes;           // the pixel scenes' palette (legacy px::Theme) until the scenes move (stage 3b)
  const Looks *looks;
};

const ThemeDef &def(Id id);
// By key, case-insensitive; COUNT when unknown.
Id fromKey(const char *key);

}  // namespace ui::theme
