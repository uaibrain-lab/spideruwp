// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>
namespace uwp_files {
// Strict framing gate for an HTTP/1.1 upload endpoint. Call before reading body.
enum class HttpFraming { ok, invalid, too_large, ambiguous };
inline HttpFraming validate_upload_framing(std::string_view length,
    bool has_transfer_encoding, bool duplicate_content_length,
    std::uint64_t& parsed, std::uint64_t max_chunk = 4ULL * 1024 * 1024) noexcept {
  if (has_transfer_encoding || duplicate_content_length) return HttpFraming::ambiguous;
  if (length.empty() || length.size() > 20) return HttpFraming::invalid;
  std::uint64_t value = 0;
  for (char ch : length) {
    if (ch < '0' || ch > '9') return HttpFraming::invalid;
    const unsigned digit = static_cast<unsigned>(ch - '0');
    if (value > (UINT64_MAX - digit) / 10) return HttpFraming::invalid;
    value = value * 10 + digit;
  }
  if (value == 0) return HttpFraming::invalid;
  if (value > max_chunk) return HttpFraming::too_large;
  parsed = value;
  return HttpFraming::ok;
}
} // namespace uwp_files
