// SPDX-License-Identifier: MIT
#pragma once
#include "staging_transaction_bridge.h"
#include <cstdint>
#include <utility>
namespace uwp_files {
// Marker refers to a trusted per-upload path, never a client-controlled path.
// Caller must serialize access and own an exclusive staging handle.
enum class MarkerState { absent, present, error };
template<class Storage, class MarkerRead, class MarkerPersist, class Reader, class Cancelled>
TransactionResult write_quarantined_staging_chunk(Storage& storage,
    const ChunkAdmission& chunk, std::uint64_t durable_offset,
    MarkerRead&& marker_read, MarkerPersist&& marker_persist,
    Reader&& reader, Cancelled&& cancelled, std::uint64_t& new_offset) {
  new_offset = durable_offset;
  if (marker_read() != MarkerState::absent) return TransactionResult::rejected;
  auto result = write_staging_chunk(storage, chunk, durable_offset,
      std::forward<Reader>(reader), std::forward<Cancelled>(cancelled), new_offset);
  if (result == TransactionResult::rollback_failed) {
    // Failure to persist must also abort the session; never publish progress.
    new_offset = durable_offset;
    (void)marker_persist();
  }
  return result;
}
} // namespace uwp_files
