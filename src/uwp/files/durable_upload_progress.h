// SPDX-License-Identifier: MIT
#pragma once
#include "concurrent_upload_budget.h"
#include <cstdint>
#include <utility>

namespace uwp_files {
// Tracks a single sequential upload's pending reservation. Only the trusted
// storage adapter may call acknowledge_durable after a successful durable flush.
// This is not a filesystem writer, nor proof of durability by itself.
class DurableUploadProgress final {
public:
  DurableUploadProgress(ConcurrentUploadBudget::Lease lease, std::uint64_t total)
      : lease_(std::move(lease)), total_(total),
        valid_(static_cast<bool>(lease_) && total != 0 && lease_.bytes() == total) {}
  DurableUploadProgress(const DurableUploadProgress&) = delete;
  DurableUploadProgress& operator=(const DurableUploadProgress&) = delete;
  bool valid() const noexcept { return valid_; }
  std::uint64_t durable() const noexcept { return durable_; }
  std::uint64_t pending() const noexcept { return lease_.bytes(); }
  bool acknowledge_durable(std::uint64_t offset, std::uint64_t bytes) noexcept {
    if (!valid_ || bytes == 0 || offset != durable_ ||
        bytes > total_ - durable_) return false;
    if (!lease_.release_written(bytes)) return false;
    durable_ += bytes;
    return true;
  }
  bool complete() const noexcept {
    return valid_ && durable_ == total_ && lease_.bytes() == 0;
  }
private:
  ConcurrentUploadBudget::Lease lease_;
  std::uint64_t total_ = 0;
  std::uint64_t durable_ = 0;
  bool valid_ = false;
};
} // namespace uwp_files
