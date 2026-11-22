// SPDX-License-Identifier: MIT
#pragma once
#include "safe_filename.h"
#include <string_view>
#include <cstddef>
namespace uwp_files {
enum class RelativePathError { ok, empty, too_long, too_deep, invalid_component, ambiguous_separator };
// A relative forward-slash UTF-16 path. Never grants filesystem access.
inline RelativePathError validate_relative_path(std::u16string_view path) noexcept {
  if (path.empty()) return RelativePathError::empty;
  if (path.size() > 2048) return RelativePathError::too_long;
  size_t depth = 0, start = 0;
  while (start < path.size()) {
    const size_t end = path.find(u'/', start);
    const size_t stop = end == std::u16string_view::npos ? path.size() : end;
    if (stop == start) return RelativePathError::ambiguous_separator;
    if (++depth > 16) return RelativePathError::too_deep;
    if (validate_name(path.substr(start, stop - start)) != NameError::ok)
      return RelativePathError::invalid_component;
    if (end == std::u16string_view::npos) return RelativePathError::ok;
    start = end + 1;
  }
  return RelativePathError::ambiguous_separator;
}
} // namespace uwp_files
