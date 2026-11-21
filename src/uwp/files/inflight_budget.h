#pragma once
#include <cstdint>
#include <mutex>
#include <unordered_map>

namespace xbox_files {
// Per-process in-flight byte budget. Never counts disk space as reserved.
// Call only after authentication and trusted storage admission.
class InflightBudget {
 public:
  explicit InflightBudget(std::uint64_t limit) : limit_(limit) {}
  InflightBudget(const InflightBudget&) = delete;
  InflightBudget& operator=(const InflightBudget&) = delete;
  bool acquire(std::uint64_t id, std::uint64_t bytes) {
    std::lock_guard<std::mutex> guard(mu_);
    if (bytes == 0 || bytes > limit_ - used_ || active_.count(id)) return false;
    active_.emplace(id, bytes);
    used_ += bytes;
    return true;
  }
  bool release(std::uint64_t id) {
    std::lock_guard<std::mutex> guard(mu_);
    auto it = active_.find(id);
    if (it == active_.end()) return false;
    used_ -= it->second;
    active_.erase(it);
    return true;
  }
  std::uint64_t used() const {
    std::lock_guard<std::mutex> guard(mu_);
    return used_;
  }
 private:
  const std::uint64_t limit_;
  mutable std::mutex mu_;
  std::uint64_t used_ = 0;
  std::unordered_map<std::uint64_t, std::uint64_t> active_;
};
} // namespace xbox_files
