// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>  // bcrypt.h needs NTSTATUS and the base Win32 types
#include <bcrypt.h>
#endif
#include "lan_session_gate.h"

namespace uwp_files {
// 256-bit bearer token. Never log or persist the plaintext token.
struct LanTokenCodec {
  using Token = LanSessionGate::Token;
  static std::string encode(const Token& token) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string result(64, '0');
    for (std::size_t i = 0; i < token.size(); ++i) {
      result[2*i] = digits[token[i] >> 4];
      result[2*i+1] = digits[token[i] & 15];
    }
    return result;
  }
  static bool decode(std::string_view value, Token& output) noexcept {
    Token candidate{};
    if (value.size() != 64) { output.fill(0); return false; }
    unsigned bad = 0;
    for (std::size_t i = 0; i < 64; ++i) {
      const unsigned char c = static_cast<unsigned char>(value[i]);
      const unsigned digit = (c >= '0' && c <= '9') ? c-'0' :
        (c >= 'a' && c <= 'f') ? c-'a'+10 : 256;
      bad |= digit >> 8;
      candidate[i/2] |= static_cast<std::uint8_t>((digit & 15) << ((i & 1) ? 0 : 4));
    }
    if (bad) { output.fill(0); return false; }
    output = candidate;
    return true;
  }
  // Windows CNG system RNG. Fail closed on non-Windows hosts and on CNG errors.
  static bool generate(Token& output) noexcept {
    output.fill(0);
#ifdef _WIN32
    Token candidate{};
    const auto status = BCryptGenRandom(nullptr, candidate.data(),
        static_cast<ULONG>(candidate.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if (status < 0) return false;
    output = candidate;
    return true;
#else
    return false;
#endif
  }
};
} // namespace uwp_files
