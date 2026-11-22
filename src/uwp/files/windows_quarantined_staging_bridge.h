// SPDX-License-Identifier: MIT
#pragma once
// Web of Shadows: Windows-only bridge from the private AppContainer marker to
// the existing transactional staging writer. This is NOT an HTTP endpoint.
#ifdef _WIN32
#include "quarantined_staging_write.h"
#include "windows_quarantine_marker.h"
#include <string>
#include <utility>
namespace uwp_files {
template<class Storage, class Reader, class Cancelled>
TransactionResult write_windows_quarantined_chunk(
    Storage& exclusive_staging, const ChunkAdmission& chunk,
    std::uint64_t durable_offset, const std::wstring& trusted_marker_path,
    Reader&& reader, Cancelled&& cancelled, std::uint64_t& new_offset) {
  new_offset = durable_offset;
  // Fail closed on missing trusted path. Never derive this from an HTTP filename.
  if (trusted_marker_path.empty()) return TransactionResult::rejected;
  auto read = [&]() -> MarkerState {
    switch (read_quarantine_marker(trusted_marker_path)) {
      case QuarantineStatus::absent: return MarkerState::absent;
      case QuarantineStatus::present: return MarkerState::present;
      default: return MarkerState::error;
    }
  };
  auto persist = [&]() -> bool {
    return persist_quarantine_marker(trusted_marker_path);
  };
  return write_quarantined_staging_chunk(
      exclusive_staging, chunk, durable_offset, read, persist,
      std::forward<Reader>(reader), std::forward<Cancelled>(cancelled), new_offset);
}
} // namespace uwp_files
#endif
