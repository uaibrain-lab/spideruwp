// SPDX-License-Identifier: MIT
#pragma once
#include "upload_chunk_gate.h"
#include <array>
#include <cstddef>
#include <cstdint>
namespace uwp_files {
// Caller authenticates and checks disk quota before invoking this pump.
// Writer must durably commit ALL bytes or return false; on any non-ok result,
// caller MUST discard/truncate the uncommitted staging chunk before resuming.
// Cancellation is checked before each read and immediately before each write.
// Neither cancellation nor callback failure automatically rolls back disk I/O.
enum class PumpResult { ok, rejected, read_failure, write_failure, cancelled };
struct NeverCancel { bool operator()() const noexcept { return false; } };
template <typename Reader, typename DurableWriter, typename Cancelled>
PumpResult pump_upload_chunk(const ChunkAdmission& chunk, Reader&& read,
                            DurableWriter&& write, std::uint64_t& committed,
                            Cancelled&& cancelled) {
  committed = 0;
  if (!chunk.length || chunk.length > 4u * 1024u * 1024u ||
      chunk.offset > chunk.total || chunk.length > chunk.total - chunk.offset)
    return PumpResult::rejected;
  std::array<unsigned char, 64u * 1024u> buffer{};
  while (committed < chunk.length) {
    if (cancelled()) return PumpResult::cancelled;
    const auto remaining = chunk.length - committed;
    const auto wanted = static_cast<std::size_t>(
        remaining < buffer.size() ? remaining : buffer.size());
    const auto received = read(buffer.data(), wanted);
    if (received != wanted) return PumpResult::read_failure;
    if (cancelled()) return PumpResult::cancelled;
    if (!write(buffer.data(), wanted)) return PumpResult::write_failure;
    committed += wanted;
  }
  return PumpResult::ok;
}
template <typename Reader, typename DurableWriter>
PumpResult pump_upload_chunk(const ChunkAdmission& chunk, Reader&& read,
                            DurableWriter&& write, std::uint64_t& committed) {
  return pump_upload_chunk(chunk, static_cast<Reader&&>(read),
                           static_cast<DurableWriter&&>(write), committed,
                           NeverCancel{});
}
} // namespace uwp_files
