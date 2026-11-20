#pragma once
#include <cstddef>
#include <string_view>

namespace lan_upload {
// ASCII-only relative upload paths. Lexical filter only: Windows handles
// must additionally enforce containment and reject reparse points.
inline bool safe_relative_path(std::string_view path) noexcept {
  if (path.empty() || path.size() > 1024 || path.front() == '/' ||
      path.back() == '/' || path.front() == '\\' || path.back() == '\\') return false;
  std::size_t begin = 0;
  while (begin < path.size()) {
    const auto end = path.find('/', begin);
    const auto stop = end == std::string_view::npos ? path.size() : end;
    const auto part = path.substr(begin, stop - begin);
    if (part.empty() || part == "." || part == ".." || part.size() > 255 ||
        part.back() == '.' || part.back() == ' ') return false;
    for (const unsigned char c : part) {
      if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) return false;
    }
    const auto dot = part.find('.');
    const auto stem = part.substr(0, dot);
    char upper[8] = {};
    if (stem.size() <= 7) {
      for (std::size_t i = 0; i < stem.size(); ++i) {
        const char c = stem[i];
        upper[i] = c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c;
      }
      const std::string_view name(upper, stem.size());
      if (name == "CON" || name == "PRN" || name == "AUX" || name == "NUL" ||
          (stem.size() == 4 && ((name.substr(0, 3) == "COM" || name.substr(0, 3) == "LPT") &&
          name[3] >= '1' && name[3] <= '9'))) return false;
    }
    if (end == std::string_view::npos) break;
    begin = end + 1;
  }
  return true;
}
} // namespace lan_upload
