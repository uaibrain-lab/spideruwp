// Standalone upload range validation for a future streaming LAN handler.
// Pure C++17; this does NOT open files or authenticate requests.
#pragma once
#include <cstdint>
#include <limits>
namespace uwp_files {
enum class ChunkError { ok, empty, too_large, overflow, beyond_total, wrong_offset, completed };
struct ChunkRequest {
  std::uint64_t offset;
  std::uint64_t length;
  std::uint64_t total;
  std::uint64_t committed;
};
constexpr std::uint64_t kMaxChunkBytes = 4ULL * 1024 * 1024;
inline ChunkError validate_chunk(ChunkRequest r) noexcept {
  if (r.committed > r.total) return ChunkError::beyond_total;
  if (r.committed == r.total) return ChunkError::completed;
  if (r.offset != r.committed) return ChunkError::wrong_offset;
  if (r.length == 0) return ChunkError::empty;
  if (r.length > kMaxChunkBytes) return ChunkError::too_large;
  if (r.offset > std::numeric_limits<std::uint64_t>::max() - r.length)
    return ChunkError::overflow;
  if (r.offset + r.length > r.total) return ChunkError::beyond_total;
  return ChunkError::ok;
}
} // namespace uwp_files
