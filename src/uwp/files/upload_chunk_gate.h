// SPDX-License-Identifier: MIT
#pragma once
#include "content_range.h"
#include "http_request_limits.h"
#include <cstdint>
#include <string_view>
namespace uwp_files {
// Preflight is pure: no network I/O or filesystem writes are authorized here.
// Call only after authenticated session lookup, then validate body byte count.
enum class ChunkPreflight { ok, framing, range };
struct ChunkAdmission { std::uint64_t offset = 0, length = 0, total = 0; };
inline ChunkPreflight preflight_chunk(std::string_view length_header,
    std::string_view range_header, bool transfer_encoding, bool duplicate_length,
    std::uint64_t durable_offset, std::uint64_t expected_total,
    ChunkAdmission& out) noexcept {
  std::uint64_t length = 0;
  if (validate_upload_framing(length_header, transfer_encoding, duplicate_length, length)
      != HttpFraming::ok) return ChunkPreflight::framing;
  ContentRange range{};
  if (!parse_content_range(range_header, range) ||
      !accept_content_range(range, durable_offset, expected_total, length))
    return ChunkPreflight::range;
  out = {range.first, length, range.total};
  return ChunkPreflight::ok;
}
} // namespace uwp_files
