// SPDX-License-Identifier: MIT
#include "staging_space_gate.h"
#include <cstdint>
#include <cstdio>
#include <limits>
int main() {
  using namespace uwp_files;
  const SpaceSnapshot good{1000, 100, 800, 200, 100, true};
  if (admit_staged_upload(good, 500) != SpaceDecision::allow) return 1;
  if (admit_staged_upload(good, 501) != SpaceDecision::quota_exceeded) return 2;
  if (admit_staged_upload(good, 0) != SpaceDecision::invalid_request) return 3;
  auto no_query = good; no_query.disk_query_succeeded = false;
  if (admit_staged_upload(no_query, 1) != SpaceDecision::unknown_space) return 4;
  auto disk = good; disk.available_bytes = 699;
  if (admit_staged_upload(disk, 500) != SpaceDecision::disk_full) return 5;
  auto bad = good; bad.used_bytes = 900;
  if (admit_staged_upload(bad, 1) != SpaceDecision::quota_exceeded) return 6;
  auto overflow = good; overflow.reserved_bytes = UINT64_MAX;
  if (admit_staged_upload(overflow, 1) != SpaceDecision::quota_exceeded) return 7;
  auto big = good; big.available_bytes = UINT64_MAX;
  big.quota_bytes = UINT64_MAX; big.used_bytes = 0; big.reserved_bytes = 0;
  big.safety_margin_bytes = 0;
  if (admit_staged_upload(big, UINT64_MAX) != SpaceDecision::allow) return 8;
  std::puts("STAGING_SPACE_GATE_OK");
}
