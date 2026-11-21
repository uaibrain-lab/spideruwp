// SPDX-License-Identifier: MIT
#pragma once
#include "upload_chunk_gate.h"
#include <array>
#include <cstddef>
#include <cstdint>
namespace uwp_files {
// Transport-agnostic bounded chunk pump. Caller MUST authenticate first.
// read(dst, capacity) returns bytes read; write(src, count) must durably
// commit the entire buffer before returning true. Short reads/writes fail closed.
// This does not open paths, perform fsync, or expose a network listener.
enum class PumpResult { ok, rejected, read_failure, write_failure };
template <typename Reader, typename DurableWriter>
PumpResult pump_upload_chunk(const ChunkAdmission& chunk, Reader&& read,
                            DurableWriter&& write, std::uint64_t& committed) {
  committed = 0;
  if (!chunk.length || chunk.length > 4u * 1024u * 1024u ||
      chunk.offset > chunk.total || chunk.length > chunk.total - chunk.offset)
    return PumpResult::rejected;
  std::array<unsigned char, 64u * 1024u> buffer{};
  while (committed < chunk.length) {
    const auto remaining = chunk.length - committed;
    const auto wanted = static_cast<std::size_t>(
        remaining < buffer.size() ? remaining : buffer.size());
    const auto received = read(buffer.data(), wanted);
    if (received != wanted) return PumpResult::read_failure;
    if (!write(buffer.data(), wanted)) return PumpResult::write_failure;
    committed += wanted;
  }
  return PumpResult::ok;
}
} // namespace uwp_files
