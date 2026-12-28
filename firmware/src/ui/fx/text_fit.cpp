#include "text_fit.h"

namespace ui::fx {

namespace {

int lineHeight(Face f, int p) { return (glyphSet(f).h + 4) * p; }  // as dotLineHeight (dot_font.cpp)

// Appends the word to the lines, breaking it between letters where it is wider than the box on its own.
void addWord(std::vector<std::string> &lines, std::string &line, int &line_n, const std::string &word, int word_n,
             int per_line)
{
  int need = line_n ? line_n + 1 + word_n : word_n;
  if (need <= per_line) {
    if (line_n) line += ' ';
    line += word;
    line_n = need;
    return;
  }
  if (line_n) {
    lines.push_back(line);
    line.clear();
    line_n = 0;
  }
  const char *s = word.c_str();
  while (*s) {
    const char *start = s;
    nextCodepoint(s);
    if (line_n == per_line) {
      lines.push_back(line);
      line.clear();
      line_n = 0;
    }
    line.append(start, s - start);
    line_n++;
  }
}

}  // namespace

std::vector<std::string> wrapText(Face face, int p, const char *text, int room_w)
{
  std::vector<std::string> lines;
  int per_line = room_w / (glyphSet(face).adv * p);
  if (per_line < 1) per_line = 1;
  std::string line, word;
  int line_n = 0, word_n = 0;
  for (const char *s = text;;) {
    char c = *s;
    if (c == ' ' || c == '\n' || c == 0) {
      if (word_n) addWord(lines, line, line_n, word, word_n, per_line);
      word.clear();
      word_n = 0;
      if (c != ' ') {  // end of a paragraph
        lines.push_back(line);
        line.clear();
        line_n = 0;
      }
      if (!c) break;
      s++;
      continue;
    }
    const char *start = s;
    nextCodepoint(s);
    word.append(start, s - start);
    word_n++;
  }
  while (lines.size() > 1 && lines.back().empty()) lines.pop_back();  // a trailing newline
  return lines;
}

TextFit fitText(Face face, const char *text, int room_w, int room_h, int max_p, int min_p)
{
  TextFit fit;
  if (min_p < 1) min_p = 1;
  if (max_p < min_p) max_p = min_p;
  for (int p = max_p; p >= min_p; p--) {
    fit.p = p;
    fit.lines = wrapText(face, p, text, room_w);
    if ((int)fit.lines.size() * lineHeight(face, p) <= room_h) return fit;
  }
  size_t rows = (size_t)(room_h / lineHeight(face, min_p));
  if (rows < 1) rows = 1;
  if (fit.lines.size() > rows) {
    fit.lines.resize(rows);
    fit.cut = true;
  }
  return fit;
}

}  // namespace ui::fx
