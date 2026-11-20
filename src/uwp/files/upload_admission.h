// SPDX-License-Identifier: MIT
#pragma once
#include "concurrent_upload_budget.h"
#include "volume_budget_probe.h"
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <utility>

namespace uwp_files {
// Fail-closed admission against a trusted, already-authorized staging folder.
// The snapshot is NOT a physical reservation, cross-process lock, or safe path opener.
class UploadAdmission final {
public:
  using Lease = ConcurrentUploadBudget::Lease;
  UploadAdmission(std::filesystem::path staging, std::uint64_t minimum_free,
                  std::uint64_t reserve_percent)
      : staging_(std::move(staging)), minimum_free_(minimum_free),
        reserve_percent_(reserve_percent), budget_(0) {}

  Lease acquire(std::uint64_t bytes) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (bytes == 0) return {};
    const auto probe = probe_volume_budget(staging_, minimum_free_, reserve_percent_);
    if (!probe.valid) return {};
    // Existing leases represent bytes that may not yet be written to disk.
    // Physical free-space snapshots do not include those future writes.
    const auto pending = budget_.reserved();
    if (pending > probe.upload_capacity) return {};
    if (!budget_.set_capacity(probe.upload_capacity)) return {};
    return budget_.acquire(bytes);
  }
  std::uint64_t reserved() const noexcept { return budget_.reserved(); }
private:
  const std::filesystem::path staging_;
  const std::uint64_t minimum_free_;
  const std::uint64_t reserve_percent_;
  mutable std::mutex mutex_;
  ConcurrentUploadBudget budget_;
};
} // namespace uwp_files
