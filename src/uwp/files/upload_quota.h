// SPDX-License-Identifier: MIT
// Per-portal bounded disk reservation accounting. Single-threaded: caller synchronizes.
#pragma once
#include <cstdint>
namespace uwp_files {
class UploadQuota final {
public:
  explicit UploadQuota(std::uint64_t capacity) noexcept : capacity_(capacity) {}
  std::uint64_t reserved() const noexcept { return reserved_; }
  std::uint64_t capacity() const noexcept { return capacity_; }
  // Caller must subtract real filesystem free-space safety margin before construction.
  bool reserve(std::uint64_t bytes) noexcept {
    if (!bytes || bytes > capacity_ - reserved_) return false;
    reserved_ += bytes;
    return true;
  }
  // Release only a reservation owned by the caller, including cancellation/error paths.
  bool release(std::uint64_t bytes) noexcept {
    if (!bytes || bytes > reserved_) return false;
    reserved_ -= bytes;
    return true;
  }
  bool set_capacity(std::uint64_t capacity) noexcept {
    if (capacity < reserved_) return false;
    capacity_ = capacity;
    return true;
  }
private:
  std::uint64_t capacity_;
  std::uint64_t reserved_ = 0;
};
} // namespace uwp_files
