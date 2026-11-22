// SPDX-License-Identifier: MIT
#pragma once
#include "relative_path_gate.h"
#include <string>
#include <string_view>
namespace uwp_files {
// Strict v1 HTTP path adapter: ASCII-only, canonical slash-separated names.
// Reject encoded input rather than risk double decoding or alternate separators.
// Caller must still enforce authorization and handle-based filesystem containment.
enum class HttpPathError { ok, malformed, invalid_path };
inline HttpPathError validate_http_file_path(std::string_view raw,
                                             std::u16string& validated) {
  validated.clear();
  if (raw.empty() || raw.size() > 2048) return HttpPathError::malformed;
  // No leading slash: caller must remove the exact, authenticated route prefix.
  for (unsigned char c : raw) {
    if (c < 0x21 || c > 0x7e || c == '%' || c == '?' || c == '#' || c == '\\') {
      return HttpPathError::malformed;
    }
  }
  std::u16string candidate;
  candidate.reserve(raw.size());
  for (unsigned char c : raw) candidate.push_back(static_cast<char16_t>(c));
  if (validate_relative_path(candidate) != RelativePathError::ok)
    return HttpPathError::invalid_path;
  validated.swap(candidate);
  return HttpPathError::ok;
}
} // namespace uwp_files
