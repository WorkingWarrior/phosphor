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
  bool basic;                 // the C64's BASIC screen (block digits centered, lines under them), no column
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
  Rgb score, dim, hot, lit, fill, edge;  // the score, secondary lines, accent, titles, the panel and its edge
};

struct RadioLook {
  // The VFD's glass: the palette's inks, the name in big dots over its unlit cells, the off things in the ghost, the
  // full line and the long genre names. Else the machines' way, in these colors (the legacy pages'):
  bool glass;
  Rgb bright, dim, accent, green, failed, line;  // the name; off; on; stereo; a failed and a playing line
  Rgb channel, time, stereo;                     // the top line's channel, clock, and STEREO while playing
  int16_t time_x;
  int16_t line_y;
  bool panels;            // raised panels behind the left part and the right one
  bool backdrop;          // the companion's dots over the picture, darkening it
  bool tracker;           // tracker rows instead of the dial
  bool stripes;           // the BASIC colors' stripes under the dial's ticks
  Rgb tick_major, tick_minor;
  uint8_t tick_w;         // the ticks' width (0: 2 px major, 1 px minor)
  bool needle_block;      // the needle as one block on a 4 px grid, in needle; else a line over a glow
  Rgb needle, needle_glow;
  bool vis_frames;        // the VU and scope boxes
  bool border_pulse;      // the border pulses to the music
  enum class Presets : uint8_t { Glass, Raised, Filled } presets;  // framed in the ghost; bevels; filled when chosen
  bool preset_frame;      // Filled: a 1 px frame in preset_frame_c
  Rgb preset_frame_c, preset_fill, preset_ink;
};

struct BlackjackLook {
  // The VFD's glass: glowing card edges and inks, a dotted wall and felt, framed buttons that light up, the palette's
  // inks; else the styles and colors below (the legacy game's).
  bool glass;
  Rgb face, edge, inkb, inkr;   // a card: its face and edge, the black and the red suits
  Rgb felt, felt2, back1, back2, wall;  // the table's two greens, a card back's two colors, the wall behind the dealer
  enum class Wall : uint8_t { Dots, Lines, Ramp, Bands } wall_style;  // Lines every 16 px, Bands every 24, Ramp: sky
  Rgb wall_line;
  const Rgb *sky;               // Ramp: top to bottom
  uint8_t sky_n;
  enum class Felt : uint8_t { Glass, Framed, Shaded, Railed } felt_style;  // Shaded: lit from the top, raised
  Rgb shade[3];                 // Shaded: the bands above, between and below felt and felt2
  Rgb frame;                    // Framed felt and buttons
  Rgb rail;                     // Railed: the rails at the felt's top and bottom
  Rgb raised_lo;                // a raised edge's shaded side
  enum class Buttons : uint8_t { Glass, Framed, Raised, Underlined } buttons;
  Rgb btn_on, btn_off, ink_on, ink_off, under_on, under_off;  // a button that takes a press, or not
  int8_t label_dy;              // the button label's nudge
  Rgb bubble_fill, bubble_edge, bubble_ink;  // the dealer's speech bubble
  Rgb ring;                     // the ring round the button to press
};

struct Looks {
  Ink bright;                 // the text a theme shows bright (titles, running): its ink, the C64's accent
  ClockLook clock;
  TimerLook timer;
  WeatherLook weather;
  MenuLook menu;
  SceneLook scene;
  RunnerLook runner;
  RadioLook radio;
  BlackjackLook blackjack;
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

// The theme in use (02 5.5): the screens are built for it and the pixel scenes draw in its look; natural: the VFD's
// scenes in their natural colors. The composition root sets it from the saved choice (app/settings/ThemePref).
// current.cpp, on the device only.
void use(Id id, bool natural);
Id inUse();

}  // namespace ui::theme
