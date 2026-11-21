// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace uwp_files {
// Transport-independent, single-use pairing gate. The caller supplies a CSPRNG
// generated 256-bit secret and monotonic milliseconds. Never log the secret.
// The mutex covers simultaneous browser requests; restart revokes all sessions.
class LanPairingGate {
 public:
  using Secret = std::array<std::uint8_t, 32>;
  explicit LanPairingGate(std::uint32_t max_attempts = 5) noexcept
      : max_attempts_(max_attempts ? max_attempts : 1) {}
  bool arm(const Secret& secret, std::uint64_t now_ms,
           std::uint64_t lifetime_ms) noexcept {
    std::lock_guard<std::mutex> lock(mu_);
    clear_locked();
    if (lifetime_ms == 0 || lifetime_ms > 300000 ||
        lifetime_ms > UINT64_MAX - now_ms) return false;
    std::uint8_t nonzero = 0;
    for (const auto byte : secret) nonzero |= byte;
    if (nonzero == 0) return false;
    secret_ = secret;
    issued_at_ = now_ms;
    deadline_ = now_ms + lifetime_ms;
    armed_ = true;
    return true;
  }
  bool authenticate(const Secret& candidate, std::uint64_t now_ms) noexcept {
    std::lock_guard<std::mutex> lock(mu_);
    if (!armed_ || now_ms < issued_at_ || now_ms >= deadline_) { clear_locked(); return false; }
    std::uint8_t difference = 0;
    for (std::size_t i = 0; i < secret_.size(); ++i)
      difference |= static_cast<std::uint8_t>(secret_[i] ^ candidate[i]);
    if (difference == 0) { clear_locked(); return true; }
    if (++attempts_ >= max_attempts_) clear_locked();
    return false;
  }
  void revoke() noexcept {
    std::lock_guard<std::mutex> lock(mu_);
    clear_locked();
  }
  // No copying of secrets or mutex.
  LanPairingGate(const LanPairingGate&) = delete;
  LanPairingGate& operator=(const LanPairingGate&) = delete;
  ~LanPairingGate() { revoke(); }
 private:
  void clear_locked() noexcept {
    secret_.fill(0);
    deadline_ = 0;
    issued_at_ = 0;
    attempts_ = 0;
    armed_ = false;
  }
  std::mutex mu_;
  Secret secret_{};
  std::uint64_t deadline_ = 0;
  std::uint64_t issued_at_ = 0;
  std::uint32_t attempts_ = 0;
  std::uint32_t max_attempts_;
  bool armed_ = false;
};
} // namespace uwp_files
