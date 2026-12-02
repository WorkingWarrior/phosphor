#pragma once

// Small std::string helpers for what the code does with text: cut, trim, case, replace, number formatting.

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <utility>

namespace str {

// s[from, to) (swapped when to < from), with both ends clamped to the string: never throws, "" when from is past the end.
inline std::string sub(const std::string &s, size_t from, size_t to = std::string::npos)
{
  if (to < from) std::swap(from, to);
  if (to > s.size()) to = s.size();
  if (from >= to) return std::string();
  return s.substr(from, to - from);
}

// Spaces, tabs and line ends off both ends, in place.
inline void trim(std::string &s)
{
  size_t b = 0, e = s.size();
  while (b < e && isspace((unsigned char)s[b])) b++;
  while (e > b && isspace((unsigned char)s[e - 1])) e--;
  s = s.substr(b, e - b);
}

inline void upper(std::string &s)
{
  for (char &c : s) c = (char)toupper((unsigned char)c);
}

inline void lower(std::string &s)
{
  for (char &c : s) c = (char)tolower((unsigned char)c);
}

// Every `from` (not empty) becomes `to`, in place.
inline void replaceAll(std::string &s, const std::string &from, const std::string &to)
{
  if (from.empty()) return;
  for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
}

// printf into a std::string.
inline std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
inline std::string fmt(const char *f, ...)
{
  char small[64];
  va_list ap;
  va_start(ap, f);
  int n = vsnprintf(small, sizeof(small), f, ap);
  va_end(ap);
  if (n < 0) return std::string();
  if ((size_t)n < sizeof(small)) return std::string(small, (size_t)n);
  std::string out((size_t)n, '\0');
  va_start(ap, f);
  vsnprintf(out.data(), (size_t)n + 1, f, ap);
  va_end(ap);
  return out;
}

}  // namespace str
