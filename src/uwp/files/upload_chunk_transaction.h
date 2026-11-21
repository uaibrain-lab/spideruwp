// SPDX-License-Identifier: MIT
#pragma once
#include "upload_chunk_pump.h"
#include <cstdint>
namespace uwp_files {
// Transaction boundary for one chunk. Storage adapter must implement rollback
// as truncate-to-offset + durable sync, on the SAME authenticated staging file.
// Never advertise progress unless the whole chunk was durably written.
// On rollback failure the session MUST be quarantined, not resumed.
enum class TransactionResult { committed, rejected, read_failure, write_failure, cancelled, rollback_failed };
template<class Reader, class Writer, class Rollback, class Cancelled>
TransactionResult transact_upload_chunk(const ChunkAdmission& chunk,
    std::uint64_t durable_offset, Reader&& reader, Writer&& writer,
    Rollback&& rollback, Cancelled&& cancelled, std::uint64_t& new_offset) {
  new_offset = durable_offset;
  if (chunk.offset != durable_offset || chunk.length == 0 ||
      chunk.length > 4u * 1024u * 1024u ||
      chunk.offset > chunk.total || chunk.length > chunk.total - chunk.offset)
    return TransactionResult::rejected;
  std::uint64_t written = 0;
  const auto outcome = pump_upload_chunk(chunk, reader, writer, written, cancelled);
  if (outcome == PumpResult::ok) {
    new_offset = durable_offset + chunk.length;
    return TransactionResult::committed;
  }
  // Even when no bytes were reported written, a failed writer may have
  // partially modified staging. Always roll back after pump admission.
  if (!rollback(durable_offset)) return TransactionResult::rollback_failed;
  switch (outcome) {
    case PumpResult::cancelled: return TransactionResult::cancelled;
    case PumpResult::read_failure: return TransactionResult::read_failure;
    case PumpResult::write_failure: return TransactionResult::write_failure;
    default: return TransactionResult::rejected;
  }
}
} // namespace uwp_files
