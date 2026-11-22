// SPDX-License-Identifier: MIT
// Pure C++17 validation for a single file name received from an untrusted LAN client.
// This is NOT a complete filesystem containment check: reparse points must be checked
// at open time, and the destination must be an app-owned StorageFolder.
#pragma once
#include <string_view>
#include <cstdint>

namespace uwp_files {
enum class NameError { ok, empty, too_long, dot_segment, separator, forbidden_character, trailing_dot_or_space, reserved_device };
inline bool ascii_equal_ignore_case(char16_t a, char16_t b) noexcept {
  if (a >= u'a' && a <= u'z') a = static_cast<char16_t>(a - 32);
  if (b >= u'a' && b <= u'z') b = static_cast<char16_t>(b - 32);
  return a == b;
}
inline bool reserved_device(std::u16string_view name) noexcept {
  const auto dot = name.find(u'.');
  const auto stem = name.substr(0, dot);
  auto eq = [stem](std::u16string_view expected) noexcept {
    if (stem.size() != expected.size()) return false;
    for (size_t i = 0; i < stem.size(); ++i)
      if (!ascii_equal_ignore_case(stem[i], expected[i])) return false;
    return true;
  };
  // Win32 reserves these device aliases even with extensions. CONIN$ and
  // CONOUT$ are also reserved console devices (not covered by CON).
  if (eq(u"CON") || eq(u"PRN") || eq(u"AUX") || eq(u"NUL") ||
      eq(u"CONIN$") || eq(u"CONOUT$")) return true;
  if (stem.size() == 4 && ((ascii_equal_ignore_case(stem[0], u'C') &&
      ascii_equal_ignore_case(stem[1], u'O') && ascii_equal_ignore_case(stem[2], u'M')) ||
      (ascii_equal_ignore_case(stem[0], u'L') && ascii_equal_ignore_case(stem[1], u'P') &&
       ascii_equal_ignore_case(stem[2], u'T'))) &&
      ((stem[3] >= u'1' && stem[3] <= u'9') ||
       stem[3] == u'\u00B9' || stem[3] == u'\u00B2' || stem[3] == u'\u00B3')) return true;
  return false;
}
inline NameError validate_name(std::u16string_view name) noexcept {
  if (name.empty()) return NameError::empty;
  if (name.size() > 255) return NameError::too_long;
  if (name == u"." || name == u"..") return NameError::dot_segment;
  if (name.back() == u'.' || name.back() == u' ') return NameError::trailing_dot_or_space;
  for (char16_t ch : name) {
    if (ch == u'/' || ch == u'\\') return NameError::separator;
    if (ch < 32 || ch == 127 || ch == u':' || ch == u'*' || ch == u'?' ||
        ch == u'"' || ch == u'<' || ch == u'>' || ch == u'|') return NameError::forbidden_character;
    // Reject unpaired surrogate halves and all surrogate pairs until a
    // UTF-16 decoder is integrated; prevents malformed normalization.
    if (ch >= 0xD800 && ch <= 0xDFFF) return NameError::forbidden_character;
    // Reject bidirectional overrides/isolates that can spoof file extensions in TV UI.
    if (ch == 0x061C || ch == 0x200E || ch == 0x200F ||
        (ch >= 0x202A && ch <= 0x202E) ||
        (ch >= 0x2066 && ch <= 0x2069)) return NameError::forbidden_character;
  }
  if (reserved_device(name)) return NameError::reserved_device;
  return NameError::ok;
}
} // namespace uwp_files
