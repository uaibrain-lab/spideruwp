// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace uwp_files {
enum class RecoveryAction { quarantine, discard_empty, resume, verify_complete };
struct RecoverySnapshot {
  std::uint64_t declared_total;
  std::uint64_t staged_size;
  std::uint64_t durable_offset;
  bool metadata_authenticated;
  bool file_contained;
  bool regular_file;
  bool exclusive_handle;
};
// Only a trusted filesystem adapter may supply this snapshot; never the LAN client.
constexpr RecoveryAction plan_recovery(const RecoverySnapshot& s) noexcept {
  if (!s.metadata_authenticated || !s.file_contained || !s.regular_file || !s.exclusive_handle ||
      s.declared_total == 0 || s.staged_size > s.declared_total ||
      s.durable_offset > s.staged_size) return RecoveryAction::quarantine;
  if (s.staged_size == 0 && s.durable_offset == 0) return RecoveryAction::discard_empty;
  // Unconfirmed tails must not be resumed without a separate durable truncate.
  if (s.staged_size != s.durable_offset) return RecoveryAction::quarantine;
  return s.durable_offset == s.declared_total ? RecoveryAction::verify_complete
                                               : RecoveryAction::resume;
}
} // namespace uwp_files
