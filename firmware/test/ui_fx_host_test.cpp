// Host tests of the pure parts of ui/theme and ui/fx: the theme table, glyph resolution, dot rasterization and the
// digit geometry of the four digit faces, the text fitting of the system pages, the canvas text of the Degraded pages.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/ui_fx_test firmware/test/ui_fx_host_test.cpp firmware/src/ui/theme/theme.cpp firmware/src/ui/theme/themes/*.cpp firmware/src/ui/fx/glyphs.cpp firmware/src/ui/fx/dot_raster.cpp firmware/src/ui/fx/digit_runs.cpp firmware/src/ui/fx/text_fit.cpp firmware/src/ui/fx/canvas.cpp && /tmp/ui_fx_test
#include <cstdio>
#include <cstring>
#include <vector>

#include "ui/fx/canvas.h"
#include "ui/fx/digit_runs.h"
#include "ui/fx/dot_raster.h"
#include "ui/fx/glyphs.h"
#include "ui/fx/text_fit.h"
#include "ui/theme/theme_def.h"

static int fails = 0;
#define CHECK(cond, ...)                                   \
  do {                                                     \
    if (!(cond)) {                                         \
      fails++;                                             \
      std::printf("FAIL line %d: %s: ", __LINE__, #cond); \
      std::printf(__VA_ARGS__);                            \
      std::printf("\n");                                   \
    }                                                      \
  } while (0)

using namespace ui;

static void themes()
{
  // The keys are persisted (NVS theme/key, legacy order): never renamed or reordered.
  const char *const KEYS[] = { "vfd", "c64", "amiga", "atari" };
  for (int i = 0; i < theme::COUNT; i++) {
    const theme::ThemeDef &t = theme::def((theme::Id)i);
    CHECK(std::strcmp(t.key, KEYS[i]) == 0, "key %d", i);
    CHECK(theme::fromKey(KEYS[i]) == (theme::Id)i, "fromKey %s", KEYS[i]);
    CHECK(t.name && *t.name, "name %d", i);
    CHECK(t.pal.ink != t.pal.surface && t.pal.accent != t.pal.surface, "contrast %d", i);
    const theme::DigitStyle &d = t.digits;
    CHECK((d.ramp == nullptr) == (d.ramp_n == 0) && (d.hot == nullptr) == (d.hot_n == 0), "ramps %d", i);
    CHECK(d.face == theme::DigitFace::Seg7 || d.ramp_n == 0 || d.ramp_n <= 12, "ramp size %d", i);
    CHECK((t.border_w == 0) || t.border_w <= 8, "border %d", i);
  }
  CHECK(theme::fromKey("AMIGA") == theme::Id::Amiga, "case-insensitive");
  CHECK(theme::fromKey("amig") == (theme::Id)theme::COUNT && theme::fromKey("") == (theme::Id)theme::COUNT, "unknown");
  CHECK(theme::from565(0xFFFF) == 0xFFFFFF && theme::from565(0) == 0, "from565 ends");
  CHECK(theme::from565(0xF800) == 0xFF0000 && theme::from565(0x07E0) == 0x00FF00, "from565 channels");
}

static void glyphs()
{
  using fx::Face;
  fx::Glyph a = fx::resolve(Face::Vfd, 'a'), A = fx::resolve(Face::Vfd, 'A');
  CHECK(a.rows && a.rows == A.rows && !a.top && !a.bot, "lower case as upper");
  fx::Glyph z = fx::resolve(Face::Vfd, 0x017C);  // ż: Z with a dot above
  CHECK(z.rows == fx::resolve(Face::Vfd, 'Z').rows && z.top, "accent above");
  fx::Glyph e = fx::resolve(Face::Vfd, 0x0119);  // ę: E with an ogonek
  CHECK(e.rows == fx::resolve(Face::Vfd, 'E').rows && e.bot, "accent below");
  fx::Glyph g = fx::resolve(Face::Vfd, fx::GHOST_CP);
  for (int r = 0; r < 7; r++) CHECK(g.rows[r] == 0x1F, "ghost row %d", r);
  fx::Glyph m = fx::resolve(Face::C64, fx::GHOST_CP);
  for (int r = 0; r < 8; r++) CHECK(m.rows[r] == 0xFF, "machine ghost row %d", r);
  CHECK(fx::resolve(Face::C64, '0').rows && fx::resolve(Face::Amiga, ':').rows, "machine digits");
  fx::Glyph sp = fx::resolve(Face::Vfd, ' ');
  for (int r = 0; r < 7; r++) CHECK(sp.rows[r] == 0, "space row %d", r);
  CHECK(fx::resolve(Face::Vfd, 0x4E00).rows == fx::resolve(Face::Vfd, '?').rows, "unknown is ?");
  const char *s = "Zażółć";
  uint32_t cps[8];
  int n = 0;
  while (*s && n < 8) cps[n++] = fx::nextCodepoint(s);
  CHECK(n == 6 && cps[2] == 0x017C && cps[5] == 0x0107, "utf-8");
  CHECK(fx::glyphCount("Zażółć") == 6, "count");
}

static void raster()
{
  const fx::GlyphSet &gs = fx::glyphSet(fx::Face::Vfd);
  for (int grow = 0; grow <= 1; grow++) {
    fx::DotSpec sp = { 4, 3, (uint8_t)grow };
    fx::DotMetrics m = fx::dotMetrics(gs, sp);
    CHECK(m.box_w == 4 * 4 + 3 + 2 * grow && m.box_h == 10 * 4 + 3 + 2 * grow, "metrics grow %d", grow);
    CHECK(m.adv == 24 && m.line_h == 44, "advance and line");
    std::vector<uint8_t> buf((size_t)m.box_w * m.box_h, 0xAA);
    fx::rasterize(gs, fx::resolve(fx::Face::Vfd, fx::GHOST_CP), sp, buf.data(), m.box_w);
    int lit = 0;
    for (uint8_t v : buf) {
      lit += v == 0xFF;
      CHECK(v == 0 || v == 0xFF, "A8 values");
    }
    int dot = 3 + 2 * grow;
    CHECK(lit == 35 * dot * dot || grow, "35 dots, got %d px", lit);  // grown dots touch at p == d + 2g
    // The first dot is at row 2 (rows 0 and 1: room for an accent above).
    CHECK(buf[(size_t)(2 * 4) * m.box_w] == 0xFF && buf[(size_t)(2 * 4 - 1) * m.box_w] == 0, "top row");
    std::vector<uint8_t> acc((size_t)m.box_w * m.box_h, 0);
    fx::rasterize(gs, fx::resolve(fx::Face::Vfd, 0x017C), sp, acc.data(), m.box_w);
    int top = 0;
    for (int y = 0; y < 4; y++)
      for (int x = 0; x < m.box_w; x++) top += acc[(size_t)y * m.box_w + x] != 0;
    CHECK(top > 0, "accent drawn above the cells");
  }
}

static void digits()
{
  using theme::DigitFace;
  fx::Run runs[160];
  int w = 0;
  // Seg7: 7 segments per digit (lit or ghost), 2 dots per colon.
  fx::DigitGeom seg = { DigitFace::Seg7, 78, 124, 12, 12 };
  int n = fx::digitRuns(seg, "88:88", runs, 160, &w);
  CHECK(n == 4 * 7 + 2, "seg runs %d", n);
  CHECK(w == 4 * 78 + 12 + 4 * 12, "seg width %d", w);
  int lit = 0;
  for (int i = 0; i < n; i++) lit += runs[i].kind == fx::RunKind::Lit;
  CHECK(lit == n, "all lit for 8");
  n = fx::digitRuns(seg, "11", runs, 160, &w);
  lit = 0;
  for (int i = 0; i < n; i++) lit += runs[i].kind == fx::RunKind::Lit;
  CHECK(n == 14 && lit == 4, "1 lights b and c");
  // The legacy VFD clock slot: digits at x 20 within the strip.
  n = fx::digitRuns(seg, "23:59", runs, 160, &w);
  for (int i = 0; i < n; i++)
    CHECK(runs[i].x >= 0 && runs[i].y >= 0 && runs[i].x + runs[i].w <= w && runs[i].y + runs[i].h <= 124, "inside %d", i);
  CHECK(20 + w <= 412, "clear of the right column, width %d", w);
  // Block faces: inside their box, rows within the ramp, no overlaps between runs of one row.
  const DigitFace faces[] = { DigitFace::ChromeBlock, DigitFace::BasicBlock, DigitFace::FlatBlock };
  for (DigitFace f : faces) {
    fx::DigitGeom g = { f, f == DigitFace::FlatBlock ? (int16_t)26 : (int16_t)11, f == DigitFace::FlatBlock ? (int16_t)120 : (int16_t)124, 0, f == DigitFace::FlatBlock ? (int16_t)12 : (int16_t)2 };
    n = fx::digitRuns(g, "12:45", runs, 160, &w);
    CHECK(n > 10 && n < 160, "face %d runs %d", (int)f, n);
    CHECK(fx::digitsWidth(g, "12:45") == w, "width alone");
    for (int i = 0; i < n; i++) {
      const fx::Run &r = runs[i];
      CHECK(r.x >= 0 && r.y >= 0 && r.x + r.w <= w && r.y + r.h <= g.h && r.row < r.rows, "face %d run %d", (int)f, i);
      for (int j = 0; j < i; j++)
        CHECK(!(runs[j].row == r.row && runs[j].x < r.x + r.w && r.x < runs[j].x + runs[j].w && runs[j].y == r.y), "overlap %d %d", i, j);
    }
    if (f == DigitFace::BasicBlock) CHECK(w <= 640 - 2 * 30, "C64 digits inside the frame, width %d", w);  // no column
    else CHECK(20 + w <= 412, "face %d clear of the right column, width %d", (int)f, w);
  }
  // The slashless zero: rows 2..5 of '0' are row 1's.
  fx::DigitGeom c = { DigitFace::BasicBlock, 8, 56, 0, 0 };
  int n0 = fx::digitRuns(c, "0", runs, 160, &w);
  CHECK(n0 > 0 && w == 64, "zero width %d", w);
  CHECK(fx::digitRuns(seg, "88:88", runs, 3, &w) == 3, "capped at max");
}

static void textFit()
{
  using fx::Face;
  // VFD: 6 px per glyph and 11 px per line at pitch 1
  auto w = fx::wrapText(Face::Vfd, 2, "HELLO WORLD AGAIN", 12 * 11);  // 11 glyphs a line
  CHECK(w.size() == 2 && w[0] == "HELLO WORLD" && w[1] == "AGAIN", "wrap: %zu '%s'", w.size(), w.empty() ? "" : w[0].c_str());
  w = fx::wrapText(Face::Vfd, 1, "A\nB\n", 600);
  CHECK(w.size() == 2 && w[0] == "A" && w[1] == "B", "newlines: %zu", w.size());
  w = fx::wrapText(Face::Vfd, 1, "\n\nX", 600);
  CHECK(w.size() == 3 && w[0].empty() && w[2] == "X", "blank lines kept: %zu", w.size());
  w = fx::wrapText(Face::Vfd, 1, "ABCDEFGHIJ", 6 * 4);  // a word wider than the box breaks between letters
  CHECK(w.size() == 3 && w[0] == "ABCD" && w[2] == "IJ", "break: %zu", w.size());
  w = fx::wrapText(Face::Vfd, 1, "\xc5\x81\xc3\xb3" "d\xc5\xba", 6 * 2);  // Łódź: letters, not bytes
  CHECK(w.size() == 2 && w[0] == "\xc5\x81\xc3\xb3" && w[1] == "d\xc5\xba", "utf-8: %zu", w.size());
  w = fx::wrapText(Face::C64, 1, "AB CD", 8 * 5);  // 8 px per glyph: "AB CD" fits exactly
  CHECK(w.size() == 1, "machine advance: %zu", w.size());

  fx::TextFit f = fx::fitText(Face::Vfd, "HI", 600, 160, 5, 1);
  CHECK(f.p == 5 && f.lines.size() == 1 && !f.cut, "short text: largest pitch %d", f.p);
  // 40 glyphs: at p5 (30 px each) 20 a line in 600 px, 2 lines x 55 px = 110 <= 120
  std::string forty(19, 'A');
  forty += ' ';
  forty += std::string(20, 'B');
  f = fx::fitText(Face::Vfd, forty.c_str(), 600, 120, 5, 1);
  CHECK(f.p == 5 && f.lines.size() == 2, "two lines at p5: p %d n %zu", f.p, f.lines.size());
  f = fx::fitText(Face::Vfd, forty.c_str(), 600, 100, 5, 1);  // 110 > 100: p4 (24 px, 25 a line), 2 x 44 = 88
  CHECK(f.p == 4 && f.lines.size() == 2, "steps down: p %d n %zu", f.p, f.lines.size());
  std::string lots;
  for (int i = 0; i < 400; i++) lots += "WORD ";
  f = fx::fitText(Face::Vfd, lots.c_str(), 600, 110, 5, 1);  // p1: 10 rows of 11 px
  CHECK(f.p == 1 && f.cut && f.lines.size() == 10, "cut: p %d n %zu cut %d", f.p, f.lines.size(), f.cut);
  f = fx::fitText(Face::Vfd, lots.c_str(), 600, 5, 5, 1);
  CHECK(f.lines.size() == 1 && f.cut, "always one line: %zu", f.lines.size());
}

// The Degraded pages' text: the dots where the glyph rows say, the glow under them, accents above and below, clipping.
// (Checked against the legacy kit's vfd::text, VFD face, p 1/2/4/8, glow on and off, Polish and Turkish accents and
// Latin-1 fallbacks: 40 of 40 pictures byte-identical when it replaced it.)
static void canvasText()
{
  using fx::Face;
  static uint16_t px[40 * 30];
  fx::Canvas c{ px, 40, 30, 40 };
  fx::canvasFill(c, 0, 0, 40, 30, 1);
  CHECK(px[0] == 1 && px[40 * 30 - 1] == 1, "fill");
  int end = fx::canvasText(c, Face::Vfd, "I", 2, 5, 1, 1, 7);
  const fx::GlyphSet &gs = fx::glyphSet(Face::Vfd);
  CHECK(end == 2 + gs.adv, "advance %d", end);
  fx::Glyph g = fx::resolve(Face::Vfd, 'I');
  int lit = 0, wrong = 0;
  for (int r = 0; r < gs.h; r++)
    for (int col = 0; col < gs.w; col++) {
      bool on = g.rows[r] & (1 << (gs.w - 1 - col));
      lit += on;
      wrong += on != (px[(5 + r) * 40 + 2 + col] == 7);
    }
  CHECK(lit > 0 && wrong == 0, "I dots: lit %d wrong %d", lit, wrong);
  fx::canvasFill(c, 0, 0, 40, 30, 1);
  fx::canvasText(c, Face::Vfd, "\xC5\xBB", 2, 5, 1, 1, 7);  // Ż: Z with a dot two rows above, in the middle
  CHECK(px[3 * 40 + 2 + 2 + gs.accent_dx] == 7, "accent above");
  fx::canvasFill(c, 0, 0, 40, 30, 1);
  fx::canvasText(c, Face::Vfd, "\xC5\x9F", 2, 5, 1, 1, 7);  // ş: a dot one row below the cell
  CHECK(px[(5 + gs.h + 1) * 40 + 2 + 2 + gs.accent_dx] == 7, "accent below");
  fx::canvasFill(c, 0, 0, 40, 30, 1);
  fx::canvasText(c, Face::Vfd, "I", 10, 10, 2, 2, 7, true, 3);
  int halo = 0, ink = 0;
  for (uint16_t v : px) halo += v == 3, ink += v == 7;
  CHECK(halo > 0 && ink == 4 * lit, "glow: halo %d ink %d", halo, ink);
  fx::canvasText(c, Face::Vfd, "WWWWWWWW", -20, 25, 2, 2, 7, true, 3);  // runs off every edge: clipped, no write outside
  CHECK(fx::canvasText(c, Face::C64, "", 4, 4, 1, 1, 7) == 4, "empty");
}

// The scenes' kit: clipping, outlines, ghost cells, seven segments. (Checked against the legacy kit's vfd::rect, frame,
// clip, text with ghosts, glow and dots, seg and textWidth: 4000 of 4000 random cases byte-identical when it replaced it.)
static void canvasKit()
{
  using fx::Face;
  static uint16_t px[60 * 40];
  fx::Canvas c{ px, 60, 40, 60 };
  fx::canvasClear(c, 0);
  fx::Canvas k = fx::canvasClip(c, 10, 5, 20, 15);
  fx::canvasClear(k, 9);
  int in = 0;
  for (int y = 0; y < 40; y++)
    for (int x = 0; x < 60; x++) in += px[y * 60 + x] == 9 && x >= 10 && x < 20 && y >= 5 && y < 15;
  int all = 0;
  for (uint16_t v : px) all += v == 9;
  CHECK(in == 100 && all == 100, "clip box: %d inside, %d in all", in, all);
  fx::canvasClear(c, 0);
  fx::canvasFrame(c, 2, 2, 10, 6, 5);
  all = 0;
  for (uint16_t v : px) all += v == 5;
  CHECK(all == 2 * 10 + 2 * 4 && px[2 * 60 + 2] == 5 && px[3 * 60 + 3] == 0, "outline %d", all);
  fx::canvasClear(c, 0);
  const fx::GlyphSet &gs = fx::glyphSet(Face::Vfd);
  fx::canvasText(c, fx::Effects{ true, false, false }, Face::Vfd, "  ", 0, 0, 1, fx::Ink{ 7, 0, 2 });
  all = 0;
  for (uint16_t v : px) all += v == 2;
  CHECK(all == 2 * gs.w * gs.h, "ghost cells %d", all);
  fx::canvasClear(c, 0);
  fx::canvasText(c, fx::Effects{}, Face::Vfd, "  ", 0, 0, 1, fx::Ink{ 7, 0, 2 });
  all = 0;
  for (uint16_t v : px) all += v != 0;
  CHECK(all == 0, "no ghosts without the effect");
  CHECK(fx::textWidth(Face::Vfd, "AB", 2) == (2 * gs.adv - (gs.adv - gs.w)) * 2 && fx::textWidth(Face::Vfd, "", 2) == 0,
        "text width");
  fx::canvasClear(c, 0);
  int end = fx::canvasSeg(c, fx::Effects{ true, true, false }, "1", 4, 4, 14, 30, 3, 2, fx::Ink{ 7, 3, 2 });
  int lit = 0, ghost = 0, halo = 0;
  for (uint16_t v : px) lit += v == 7, ghost += v == 2, halo += v == 3;
  CHECK(end == 4 + 14 + 2 && lit > 0 && ghost > lit && halo > 0, "seg 1: end %d lit %d ghost %d halo %d", end, lit, ghost,
        halo);
  fx::canvasSeg(c, fx::Effects{}, "8:8", -30, -10, 40, 70, 6, 3, fx::Ink{ 7 });  // off the edges: clipped
}

int main()
{
  themes();
  glyphs();
  raster();
  digits();
  textFit();
  canvasText();
  canvasKit();
  if (fails) {
    std::printf("%d FAILED\n", fails);
    return 1;
  }
  std::printf("ui fx host test: all passed\n");
  return 0;
}
