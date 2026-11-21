// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstdint>
#include <mutex>
#include "lan_pairing_gate.h"

namespace uwp_files {
// In-memory authorization only. Restart/revoke invalidates all tokens.
// The HTTP layer must enforce same-origin policy, rate limits and transport security.
class LanSessionGate {
 public:
  using Token = LanPairingGate::Secret;
  bool establish(const Token& token, std::uint64_t now, std::uint64_t ttl) noexcept {
    std::lock_guard<std::mutex> lock(mu_);
    clear();
    if (!ttl || ttl > 3600000 || ttl > UINT64_MAX - now) return false;
    std::uint8_t bits = 0;
    for (auto b : token) bits |= b;
    if (!bits) return false;
    token_ = token;
    issued_ = now;
    deadline_ = now + ttl;
    active_ = true;
    return true;
  }
  bool authorize(const Token& candidate, std::uint64_t now) noexcept {
    std::lock_guard<std::mutex> lock(mu_);
    if (!active_ || now < issued_ || now >= deadline_) { clear(); return false; }
    std::uint8_t difference = 0;
    for (std::size_t i=0; i<token_.size(); ++i) difference |= token_[i] ^ candidate[i];
    return difference == 0;
  }
  void revoke() noexcept { std::lock_guard<std::mutex> lock(mu_); clear(); }
  ~LanSessionGate() { revoke(); }
  LanSessionGate(const LanSessionGate&) = delete;
  LanSessionGate& operator=(const LanSessionGate&) = delete;
  LanSessionGate() = default;
 private:
  void clear() noexcept { token_.fill(0); issued_=deadline_=0; active_=false; }
  std::mutex mu_;
  Token token_{};
  std::uint64_t issued_=0, deadline_=0;
  bool active_=false;
};
} // namespace uwp_files
