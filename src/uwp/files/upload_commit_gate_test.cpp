// SPDX-License-Identifier: MIT
#include "upload_commit_gate.h"
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace uwp_files;
#define CHECK(x) do { if (!(x)) std::abort(); } while (false)
int main() {
  CommitEvidence e{(std::uint64_t{1} << 33), (std::uint64_t{1} << 33), true, true, true, true};
  CHECK(check_upload_promotion(e) == CommitGateError::ok);
  e.persisted_bytes--;
  CHECK(check_upload_promotion(e) == CommitGateError::incomplete);
  e.persisted_bytes = e.expected_bytes;
  e.sha256_present = false;
  CHECK(check_upload_promotion(e) == CommitGateError::digest_missing);
  e.sha256_present = true; e.sha256_matches = false;
  CHECK(check_upload_promotion(e) == CommitGateError::digest_mismatch);
  e.sha256_matches = true; e.durable_flush_succeeded = false;
  CHECK(check_upload_promotion(e) == CommitGateError::not_durable);
  e.durable_flush_succeeded = true; e.destination_verified = false;
  CHECK(check_upload_promotion(e) == CommitGateError::destination_unverified);
  e.destination_verified = true; e.expected_bytes = 0;
  CHECK(check_upload_promotion(e) == CommitGateError::invalid_total);
  e.expected_bytes = std::numeric_limits<std::uint64_t>::max();
  e.persisted_bytes = e.expected_bytes;
  CHECK(check_upload_promotion(e) == CommitGateError::ok);
  std::cout << "UPLOAD_COMMIT_GATE_OK\n";
}
