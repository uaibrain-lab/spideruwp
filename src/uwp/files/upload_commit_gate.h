// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace uwp_files {
// Policy gate only. Caller must perform SHA-256 verification, durable flush,
// reparse-safe destination checks and atomic rename independently.
enum class CommitGateError { ok, invalid_total, incomplete, digest_missing, digest_mismatch, not_durable, destination_unverified };
struct CommitEvidence {
  std::uint64_t expected_bytes = 0;
  std::uint64_t persisted_bytes = 0;
  bool sha256_present = false;
  bool sha256_matches = false;
  bool durable_flush_succeeded = false;
  bool destination_verified = false;
};
inline CommitGateError check_upload_promotion(const CommitEvidence& e) noexcept {
  if (e.expected_bytes == 0) return CommitGateError::invalid_total;
  if (e.persisted_bytes != e.expected_bytes) return CommitGateError::incomplete;
  if (!e.sha256_present) return CommitGateError::digest_missing;
  if (!e.sha256_matches) return CommitGateError::digest_mismatch;
  if (!e.durable_flush_succeeded) return CommitGateError::not_durable;
  if (!e.destination_verified) return CommitGateError::destination_unverified;
  return CommitGateError::ok;
}
} // namespace uwp_files
