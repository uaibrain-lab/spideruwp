// SPDX-License-Identifier: MIT
#pragma once
#include "upload_quota.h"
#include <cstdint>
#include <utility>
namespace uwp_files {
// RAII ownership of one successful quota reservation. Caller serializes quota access.
// Quota must outlive leases. This is not a physical disk-space or process lock.
class UploadQuotaLease final {
public:
  UploadQuotaLease() noexcept = default;
  UploadQuotaLease(const UploadQuotaLease&) = delete;
  UploadQuotaLease& operator=(const UploadQuotaLease&) = delete;
  UploadQuotaLease(UploadQuotaLease&& other) noexcept { take(other); }
  UploadQuotaLease& operator=(UploadQuotaLease&& other) noexcept {
    if (this != &other) { reset(); take(other); }
    return *this;
  }
  ~UploadQuotaLease() { reset(); }
  static UploadQuotaLease acquire(UploadQuota& quota, std::uint64_t bytes) noexcept {
    UploadQuotaLease lease;
    if (quota.reserve(bytes)) { lease.quota_ = &quota; lease.bytes_ = bytes; }
    return lease;
  }
  explicit operator bool() const noexcept { return quota_ != nullptr; }
  std::uint64_t bytes() const noexcept { return bytes_; }
  void reset() noexcept {
    if (quota_) { quota_->release(bytes_); quota_ = nullptr; bytes_ = 0; }
  }
private:
  void take(UploadQuotaLease& other) noexcept {
    quota_ = std::exchange(other.quota_, nullptr);
    bytes_ = std::exchange(other.bytes_, 0);
  }
  UploadQuota* quota_ = nullptr;
  std::uint64_t bytes_ = 0;
};
} // namespace uwp_files
