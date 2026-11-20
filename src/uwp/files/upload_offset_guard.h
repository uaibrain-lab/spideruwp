// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace uwp_files {
// Stateless sequential chunk guard. The caller MUST serialize writes and read
// persisted_offset from trusted server-side state, never the HTTP client.
enum class ChunkError { ok, invalid_total, invalid_chunk, offset_mismatch, exceeds_total, overflow };
struct ChunkRequest {
  std::uint64_t total;
  std::uint64_t persisted_offset;
  std::uint64_t requested_offset;
  std::uint64_t chunk_bytes;
};
inline ChunkError validate_chunk(const ChunkRequest& r, std::uint64_t max_chunk = 4ULL * 1024 * 1024) noexcept {
  if (!r.total) return ChunkError::invalid_total;
  if (!max_chunk || !r.chunk_bytes || r.chunk_bytes > max_chunk) return ChunkError::invalid_chunk;
  if (r.requested_offset != r.persisted_offset) return ChunkError::offset_mismatch;
  if (r.persisted_offset > r.total) return ChunkError::exceeds_total;
  if (r.chunk_bytes > UINT64_MAX - r.requested_offset) return ChunkError::overflow;
  if (r.chunk_bytes > r.total - r.requested_offset) return ChunkError::exceeds_total;
  return ChunkError::ok;
}
} // namespace uwp_files
