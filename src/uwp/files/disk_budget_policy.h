// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace uwp_files {
struct DiskBudgetInput {
  std::uint64_t free_bytes;
  std::uint64_t existing_staging_bytes;
  std::uint64_t minimum_free_bytes;
  std::uint64_t free_space_percent_reserve; // 0..100
};
struct DiskBudgetResult { bool valid; std::uint64_t new_upload_capacity; };
constexpr DiskBudgetResult compute_disk_budget(DiskBudgetInput in) noexcept {
  if (in.free_space_percent_reserve > 100) return {false, 0};
  const auto quotient = in.free_bytes / 100;
  const auto remainder = in.free_bytes % 100;
  const auto percent = in.free_space_percent_reserve;
  const auto reserve = quotient * percent + (remainder * percent + 99) / 100;
  const auto floor = reserve > in.minimum_free_bytes ? reserve : in.minimum_free_bytes;
  if (floor >= in.free_bytes) return {true, 0};
  // Existing staging is already reflected in free_bytes: never double-subtract.
  (void)in.existing_staging_bytes;
  return {true, in.free_bytes - floor};
}
} // namespace uwp_files
