// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace uwp_files {
// Reconcile a persisted upload manifest against trusted staging-file metadata.
// Caller must first open the staging file safely (no reparse traversal), lock
// it, and obtain its actual size. Never accept offsets supplied by a client.
struct RecoveryDecision {
  bool resume = false;
  bool discard = false;
  std::uint64_t offset = 0;
};
inline RecoveryDecision reconcile_upload(std::uint64_t declared_total,
                                         std::uint64_t manifest_durable,
                                         std::uint64_t staged_size,
                                         bool manifest_authenticated,
                                         bool staging_handle_verified,
                                         bool quarantine_marker_present = false) noexcept {
  // Once quarantined, an upload must never be resumed automatically, even if
  // its manifest and staging file later appear to match. Manual cleanup is
  // required. The marker must be read from trusted server-side storage.
  if (quarantine_marker_present || !manifest_authenticated || !staging_handle_verified ||
      declared_total == 0 || manifest_durable > declared_total ||
      staged_size > declared_total || staged_size != manifest_durable)
    return {false, true, 0};
  return {true, false, staged_size};
}
} // namespace uwp_files
