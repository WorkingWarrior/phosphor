# Deliberate visual changes

Where a migrated screen does not reproduce the legacy picture pixel for pixel, on purpose. Each entry: what changed,
why, and which captures show it. The owner reviews this list against `reference/` at closure (`03`, closure gate
"Themes keep their character").

## Stage 2

| Where | Change | Why |
|---|---|---|
| Brightness overlay, all themes | Drawn in the current theme (surface as scrim, theme text face, accent segments, ghost slots) instead of the fixed DESIGN.md amber/gray bar with Helvetica (U8g2) text | The overlay is a native component on LVGL's top layer (`02` 6.1); its text now uses the theme fonts (D-1) and needs no 220 KB copy of the picture |
| Brightness overlay, Degraded mode | Not shown | It is an LVGL object; Degraded mode has no LVGL. Degraded is transitional (stage 4 removes the legacy renderer it uses) |

## Stage 3a: clock

| Where | Change | Why |
|---|---|---|
| VFD clock, 7-segment digits | Segments are rounded bars (radius t/2) with a rounded glow, not chamfered hexagons | One native fill per segment (`lv_draw_fill` with a radius) instead of a per-pixel chamfer; the character (lit cyan bars over ghost 8s with a glow) stays |
| VFD clock, alarm time | Same rounded segments, no ghosts (as before) | Same digit renderer as the main time |
| Amiga clock, chrome digits | The chrome is a 12-band ramp with a vertical gradient inside each block run, instead of 2-px stripes from a 36-entry table | One gradient fill per merged run (`fx::digits`) instead of one rectangle per 2-px stripe per cell; the bands, outline and purple shadow stay |
| 2600 clock, colon | The colon is the middle column of the 3x5 grid (two 26x24 blocks) instead of two 12x12 squares | The colon is a glyph of the same block grid as the digits (`fx::digit_runs`); no special case |
| C64 clock, block digits | Colon keeps a whole 8-column cell (as before); digits are one fill per merged horizontal run | Same picture; fewer draw calls |
| Amiga clock, right panel | Lit/shaded panel edges are LVGL borders on two sides each; the darkening is a 50 % black background | A native style (bg opacity, border sides) instead of halving every pixel under the panel; the same result within rounding |
| 2600 clock, right column shade | A black background at opacity 160/255 (62.5 %) | Native style instead of the legacy shift-and-add (which kept 3/8 of the picture); same darkness within rounding |
| Clock, wake from screen off | The page lights at once; the unfold transition is not played on the native clock | The unfold is a frame-copy effect of the bridge (`anim_` buffer); a native transition belongs to `crt_transition` (not in this stage) |

## Stage 3a: timer

| Where | Change | Why |
|---|---|---|
| All themes, progress | An `lv_bar` (track in the theme's ghost, indicator in the accent on VFD, the bright text color on the machines); the VFD glow is an outline on the indicator | Native widget instead of two rectangles drawn per frame |
| Amiga, step buttons | The theme's panel style (surface with the light bevel border) instead of a grey box with a two-sided bevel | One shared style for the Workbench panels |
| Machines, digits | The theme's digit face (`fx::digits`) at the legacy cell sizes; the colon is a narrow glyph on Amiga and 2600 (a full cell before) | Same renderer as the clock; the C64 keeps a full-cell colon and gets a timer-specific style (the light BASIC wash with a dark rim, as before) |
| 2600, digits | The theme's shadow (blue, 4 px) instead of a black shadow and black rim | The timer uses the theme's digit style like the clock |
| Column texts | Long lines roll round with LVGL's circular label scroll; the title is clipped at the screen edge (as before) | Native long mode instead of a hand-rolled scroll offset |
| C64, state line when the time is up | The theme accent (BASIC green) instead of the C64 red | The palette has no separate alert color; adding one is a theme-table change left for review |

## Stage 3a: weather

| Where | Change | Why |
|---|---|---|
| Machines, next days | The VFD's 9x5 pictograms at 2 px (the sun in the accent: gold, peach on the 2600) instead of the machines' own rectangle icons | One set of pictograms for all themes |
| VFD, next days | The degree is a small ring like the machines' instead of the `°` glyph | One layout for all themes |
| VFD, condition | Big letters with the readings beside them whenever they fit before the days (the machines' rule), instead of "six letters or fewer" | One rule |
| Machines, texts | The dark rim is the dot label's glow layer in black (about a pixel) instead of eight 2 px offset copies | Native dot label layers |
| 2600, temperature | The theme's digit style (as on the clock and timer) instead of the grey ramp | The page uses the theme's digit style |

## Stage 3a: radio

| Where | Change | Why |
|---|---|---|
| C64, border pulse | The loading stripes are drawn by a draw callback on one screen-sized object, only the four border strips invalidated, instead of a container style animation as `02-target-architecture.md` 6.1 suggests | A style animation cannot give 4 px stripes in up to eight colors that step with the music; the callback stays inside LVGL's draw pipeline and invalidation |
| Equalizer, all looks | One `fx/visualizer` widget (bars, peaks, mirror, VU, scope) drawn with LVGL fills, lines and arcs; looks are close to the legacy ones, not pixel-identical (VU scale and needle start at the box's bottom edge, scope graticule as dashed lines) | One widget for all themes, look index from NVS as before |
| Companion (dancers, cassette) | Shown through `fx/dot_matrix` (the cells from the legacy animation; LVGL canvas) | Native dot matrix; the animation itself is a 3b item |
| Amiga, chosen preset | Black label without its drop shadow on the orange button | The shadow made the label unreadable on orange |
| Volume while it changes | Shown inline under the station name on every theme (the page hides the global volume overlay) | As the legacy page did on the VFD; now one rule |

## Stage 3b: scenes

| Page | Legacy | Native | Why |
|---|---|---|---|
| All scenes | the corner time (and the aquarium's temperature) drawn into the picture with the VFD font in the scene's ink; on the machines' wave an 8-copy black outline | a dot label right-aligned 12 px from the right edge, same font size, the scene's ink; on the machines a black glow rim instead of the outline | the text is a component over the picture, so it no longer has to be redrawn into each frame |
| All scenes except hourglass | `theme::decorate()` border rectangles drawn into the canvas | the theme's `styles().frame` box | the frame is the theme's style, shared with the other native pages |


## Stage 3c: tools and play menus, the five tools

| Where | Legacy | Native | Why |
|---|---|---|---|
| Menus, C64 | tiles in the light purple, icons and names white | tiles in the light purple, icons and names in the theme accent (BASIC yellow-green) | the theme has no white role; the ink equals the tile fill, the accent is the readable role on it |
| Menus, Amiga | names wider than the tile overflowed it (LATARNIK) | a name wider than the tile closes up its letters (`kit.h` `fitText`) | readable in the tile; same rule for the tools' long lines |
| Coin, machines | gold/silver coin with bands and a star-sky backdrop | the coin as two ellipses (face in ink or accent, rim in dim) on the theme surface, letter in surface color | palette roles instead of per-theme pictures; the backdrop belongs to the legacy `RetroWorld` art |
| Breathe, machines | nested colored square frames on a star sky | the VFD layout: one ghost outline, the square in ink with the glow halo where the theme has one | one layout for all themes |
| Score, machines | per-side colored court bands, dotted net | the theme surface, a dim net line, the digits in the theme's reading digit style (`readingDigits`) | palette roles; the digit style is the theme's, as on the clock and timer |
| Score, VFD | two digit cells with an unlit `8` ghost | the score's digits only, centered | `fx::digits` draws the number; ghost cells are a clock-face detail |
| Level, machines | wood beam with outlined `mtext` labels | vial and round vial outlines in the frame color, bubble/dot in ink or accent when level, texts in the theme's text face | palette roles and the theme text face |
| Lamp | unchanged: the whole screen in the lamp color, the name on a plate for 1.5 s | same; the banner is hidden while the lamp is open | — |
| Texts on the C64 | white with a dark shadow | the theme ink (light purple) on the surface | the stage 2 C64 palette roles, as on the other native pages |

## Stage 3d: games

| Where | Legacy | Native | Why |
|---|---|---|---|
| 21, match line and hand result | long Polish lines overflowed the felt | a line wider than its room closes up its letters (`fitText`) | readable inside the felt |
| Keeper | the unlit segments drawn per frame over the backdrop, then the shadows and the lit segments | the unlit segments baked into the backdrop once; shadows and lit segments as images over it | the shadow now falls on the baked ghost instead of under it: a sub-LSB color difference where a lit segment's shadow meets a ghost |
| Runner, panels | the title and hint lines at fixed sizes; on the machines' wider fonts and in Polish they ran out of the panel and over the best score | a line too wide for the panel takes the largest smaller pitch that fits, then closes up its letters | the text stays inside the panel |
| Runner, score and best score | could reach under the panel on the machines' fonts | closed up to end before the panel | the panel no longer covers them |
| Runner, C64 frame | border rectangles drawn into the picture on C64 only | the theme's `styles().frame` box (only the C64 has one) | the frame is the theme's style, as on the other native pages |
| Runner, debug frame times | `show_fps` drew gap/draw times at the top right | removed | the frame split is in `/diag` |

## Stage 3e: system pages and settings

| Where | Legacy | Native | Why |
|---|---|---|---|
| Info, message, setup, notices | U8g2 fonts (Helvetica-like), one look for every theme | the theme's own dot face (01 D-1 option A) with a title, rule and status (Wi-Fi bars, charge) | one font family per theme; U8g2 is no longer called |
| Info title | the Turkish literal `Sistem` in every language | `T("SYSTEM")` | translated like every other text |
| Message | the largest U8g2 font that fits | the largest dot pitch (up to 4) whose word-wrapped lines fit (`ui/fx/text_fit`); short texts centered | same rule, in the theme's face; Polish letters wrap correctly (UTF-8 aware) |
| Setup QR code | light modules on dark in the dark themes | dark on light in every theme (lv_qrcode), quiet zone included | the usual contrast phone cameras expect; decoded from the panel capture in all four themes (zbar) [HW] |
| Settings, all themes | the VFD kit's 6 px font in every theme | the theme's dot face; on the 8 px faces (C64, Amiga) a line too wide closes its letters by up to two pitches, then wraps, then drops to the smaller pitch | the page looks like its theme; no text runs under the QR code |
| Settings, Wi-Fi network name | cut at 17 characters | wrapped | nothing hidden |
| Settings, "hold again" question | the legacy banner drawn into the page | the native banner component | same banner as the other native pages |
| C64 settings | selected row and value in the light ink | the stage 2 C64 roles: the selected row and value in `Ink`, darker than `Dim` on this theme | theme roles as on the other C64 native pages; same open contrast item as 3c |
| Weather forecast view (a tap on the weather page) | VFD kit text and 9 x 5 icons with gaps between the dots, a glow behind them on VFD | the same layout in the theme's dot face; the icons are solid 6 px blocks with no glow; the low and the rain chance in `Dim`, the rain chance in `Accent` from 50 % | last legacy page; the layout is unchanged |
