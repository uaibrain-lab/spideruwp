// SPDX-License-Identifier: MIT
#pragma once
#include "disk_budget_policy.h"
#include <cstdint>
#include <filesystem>
#include <system_error>
namespace uwp_files {
struct VolumeBudgetProbe {
  bool valid = false;
  std::uint64_t available_bytes = 0;
  std::uint64_t upload_capacity = 0;
  std::error_code error;
};
// Caller supplies a trusted AppContainer-authorized staging directory.
// Snapshot only: not a reservation or a reparse-safe containment guarantee.
inline VolumeBudgetProbe probe_volume_budget(
    const std::filesystem::path& authorized_staging_directory,
    std::uint64_t minimum_free_bytes, std::uint64_t reserve_percent) noexcept {
  VolumeBudgetProbe out;
  if (authorized_staging_directory.empty() || reserve_percent > 100) return out;
  std::error_code ec;
  const auto status = std::filesystem::symlink_status(authorized_staging_directory, ec);
  if (ec) { out.error = ec; return out; }
  if (!std::filesystem::is_directory(status) || std::filesystem::is_symlink(status)) return out;
  const auto info = std::filesystem::space(authorized_staging_directory, ec);
  if (ec || info.available == static_cast<std::uintmax_t>(-1)) {
    out.error = ec; return out;
  }
  if (info.available > UINT64_MAX) return out;
  const auto budget = compute_disk_budget({static_cast<std::uint64_t>(info.available), 0,
                                             minimum_free_bytes, reserve_percent});
  if (!budget.valid) return out;
  out.valid = true;
  out.available_bytes = static_cast<std::uint64_t>(info.available);
  out.upload_capacity = budget.new_upload_capacity;
  return out;
}
} // namespace uwp_files
