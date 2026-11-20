// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>

namespace uwp_files {
// Per-process accounting only. Capacity must be derived from trusted free-space
// information minus a safety margin. Does not reserve physical disk blocks.
class ConcurrentUploadBudget final {
  struct State {
    explicit State(std::uint64_t cap) : capacity(cap) {}
    std::mutex mutex;
    std::uint64_t capacity;
    std::uint64_t reserved = 0;
  };
public:
  class Lease final {
  public:
    Lease() noexcept = default;
    Lease(const Lease&) = delete;
    Lease& operator=(const Lease&) = delete;
    Lease(Lease&& other) noexcept { *this = std::move(other); }
    Lease& operator=(Lease&& other) noexcept {
      if (this != &other) {
        reset();
        state_ = std::move(other.state_);
        bytes_ = std::exchange(other.bytes_, 0);
      }
      return *this;
    }
    ~Lease() { reset(); }
    explicit operator bool() const noexcept { return state_ != nullptr; }
    std::uint64_t bytes() const noexcept { return bytes_; }
    // Call ONLY after a trusted storage adapter has durably flushed these bytes.
    // The volume's next free-space probe already accounts for written bytes;
    // retaining their quota would double-count them. Invalid calls are inert.
    bool release_written(std::uint64_t durable_bytes) noexcept {
      if (!state_ || durable_bytes == 0) return false;
      std::lock_guard<std::mutex> lock(state_->mutex);
      if (durable_bytes > bytes_) return false;
      bytes_ -= durable_bytes;
      state_->reserved -= durable_bytes;
      return true;
    }
    void reset() noexcept {
      if (!state_) return;
      {
        std::lock_guard<std::mutex> lock(state_->mutex);
        state_->reserved -= bytes_; // exclusively owned successful reservation
      }
      state_.reset();
      bytes_ = 0;
    }
  private:
    friend class ConcurrentUploadBudget;
    Lease(std::shared_ptr<State> state, std::uint64_t bytes) noexcept
        : state_(std::move(state)), bytes_(bytes) {}
    std::shared_ptr<State> state_;
    std::uint64_t bytes_ = 0;
  };

  explicit ConcurrentUploadBudget(std::uint64_t capacity)
      : state_(std::make_shared<State>(capacity)) {}
  ConcurrentUploadBudget(const ConcurrentUploadBudget&) = delete;
  ConcurrentUploadBudget& operator=(const ConcurrentUploadBudget&) = delete;

  Lease acquire(std::uint64_t bytes) {
    auto state = state_;
    std::lock_guard<std::mutex> lock(state->mutex);
    if (bytes == 0 || bytes > state->capacity - state->reserved) return {};
    state->reserved += bytes;
    return Lease(std::move(state), bytes);
  }
  bool set_capacity(std::uint64_t capacity) noexcept {
    std::lock_guard<std::mutex> lock(state_->mutex);
    if (capacity < state_->reserved) return false;
    state_->capacity = capacity;
    return true;
  }
  std::uint64_t reserved() const noexcept {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->reserved;
  }
  std::uint64_t capacity() const noexcept {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->capacity;
  }
private:
  std::shared_ptr<State> state_;
};
} // namespace uwp_files
