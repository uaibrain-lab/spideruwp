// SPDX-License-Identifier: MIT
#pragma once
#include "upload_chunk_transaction.h"
#include <cstdint>
#include <cstddef>
#include <limits>
namespace uwp_files {
// Storage must be an exclusively owned, authorized staging file handle.
// Caller serializes chunks and persists the new offset after success.
template<class Storage, class Reader, class Cancelled>
TransactionResult write_staging_chunk(Storage& storage, const ChunkAdmission& chunk,
    std::uint64_t durable_offset, Reader&& reader, Cancelled&& cancelled,
    std::uint64_t& new_offset) {
  new_offset = durable_offset;
  std::uint64_t actual = 0;
  if (!storage.size(actual) || actual != durable_offset)
    return TransactionResult::rejected;
  std::uint64_t next = durable_offset;
  auto writer = [&](const unsigned char* bytes, std::size_t count) {
    if (count == 0 || count > std::numeric_limits<std::uint32_t>::max()) return false;
    if (!storage.append_durable(next, bytes, static_cast<std::uint32_t>(count))) return false;
    next += static_cast<std::uint64_t>(count);
    return true;
  };
  auto rollback = [&](std::uint64_t offset) {
    if (!storage.rollback_durable(offset)) return false;
    std::uint64_t verified = 0;
    return storage.size(verified) && verified == offset;
  };
  const auto result = transact_upload_chunk(chunk, durable_offset, reader, writer, rollback,
                                            cancelled, new_offset);
  if (result != TransactionResult::committed) return result;
  // A storage adapter must not acknowledge a complete chunk while exposing
  // an unexpected file size. Never publish an offset on such a mismatch.
  std::uint64_t confirmed_size = 0;
  if (!storage.size(confirmed_size) || confirmed_size != new_offset) {
    new_offset = durable_offset;
    return rollback(durable_offset)
        ? TransactionResult::write_failure : TransactionResult::rollback_failed;
  }
  return TransactionResult::committed;
}
} // namespace uwp_files
