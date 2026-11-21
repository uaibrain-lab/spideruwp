// SPDX-License-Identifier: MIT
#pragma once
// Atomic in-process admission against trusted disk/quota snapshots.
// NOT a durable disk reservation; caller must serialize all local writers
// and refresh disk state before accepting each upload.
#include "staging_space_gate.h"
#include <cstdint>
#include <mutex>
#include <unordered_map>
namespace uwp_files {
class UploadReservations {
 public:
  explicit UploadReservations(std::uint64_t max_inflight) : max_inflight_(max_inflight) {}
  UploadReservations(const UploadReservations&) = delete;
  UploadReservations& operator=(const UploadReservations&) = delete;
  SpaceDecision acquire(std::uint64_t id, std::uint64_t remaining,
                        SpaceSnapshot trusted) {
    std::lock_guard<std::mutex> lock(mu_);
    if (id == 0 || remaining == 0 || entries_.count(id))
      return SpaceDecision::invalid_request;
    if (remaining > max_inflight_ - reserved_)
      return SpaceDecision::quota_exceeded;
    if (trusted.reserved_bytes > UINT64_MAX - reserved_)
      return SpaceDecision::quota_exceeded;
    trusted.reserved_bytes += reserved_;
    const auto decision = admit_staged_upload(trusted, remaining);
    if (decision != SpaceDecision::allow) return decision;
    entries_.emplace(id, remaining);
    reserved_ += remaining;
    return SpaceDecision::allow;
  }
  // Call only after the storage adapter confirms bytes durably written.
  // Remaining bytes are still reserved; failed/duplicate acknowledgements
  // must never release quota. No disk-space snapshot is inferred here.
  bool confirm_durable(std::uint64_t id, std::uint64_t bytes) {
    std::lock_guard<std::mutex> lock(mu_);
    const auto it = entries_.find(id);
    if (it == entries_.end() || bytes == 0 || bytes > it->second)
      return false;
    it->second -= bytes;
    reserved_ -= bytes;
    // Retain the entry at zero until explicit release to reject ID reuse.
    return true;
  }
  // Trusted recovery adapter may inspect remaining reservation under lock.
  // A zero remaining value is valid for an active completed session.
  // Never derive durable offsets from this in-memory counter after a restart.
  bool remaining_for(std::uint64_t id, std::uint64_t& out) const {
    std::lock_guard<std::mutex> lock(mu_);
    const auto it = entries_.find(id);
    if (it == entries_.end()) return false;
    out = it->second;
    return true;
  }
  // Cancellation returns outstanding bytes and releases them atomically;
  // storage cleanup MUST happen separately, and may fail after this call.
  bool cancel(std::uint64_t id, std::uint64_t& outstanding) {
    std::lock_guard<std::mutex> lock(mu_);
    const auto it = entries_.find(id);
    if (it == entries_.end()) return false;
    outstanding = it->second;
    reserved_ -= it->second;
    entries_.erase(it);
    return true;
  }
  bool release(std::uint64_t id) {
    std::lock_guard<std::mutex> lock(mu_);
    const auto it = entries_.find(id);
    if (it == entries_.end()) return false;
    reserved_ -= it->second;
    entries_.erase(it);
    return true;
  }
  std::uint64_t reserved() const {
    std::lock_guard<std::mutex> lock(mu_);
    return reserved_;
  }
 private:
  const std::uint64_t max_inflight_;
  mutable std::mutex mu_;
  std::uint64_t reserved_ = 0;
  std::unordered_map<std::uint64_t, std::uint64_t> entries_;
};
} // namespace uwp_files
