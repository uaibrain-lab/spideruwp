// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <string_view>
namespace uwp_files {
struct ContentRange { std::uint64_t first, last, total; };
// Strict single-range request parser; rejects overflow, wildcards and ambiguous syntax.
inline bool parse_content_range(std::string_view input, ContentRange& out) noexcept {
  constexpr std::string_view prefix = "bytes ";
  if (input.substr(0, prefix.size()) != prefix) return false;
  input.remove_prefix(prefix.size());
  auto number = [&](std::uint64_t& value) noexcept {
    if (input.empty() || input.front() < '0' || input.front() > '9') return false;
    value = 0;
    do {
      const unsigned digit = static_cast<unsigned>(input.front() - '0');
      if (value > (UINT64_MAX - digit) / 10) return false;
      value = value * 10 + digit;
      input.remove_prefix(1);
    } while (!input.empty() && input.front() >= '0' && input.front() <= '9');
    return true;
  };
  ContentRange parsed{};
  if (!number(parsed.first) || input.empty() || input.front() != '-') return false;
  input.remove_prefix(1);
  if (!number(parsed.last) || input.empty() || input.front() != '/') return false;
  input.remove_prefix(1);
  if (!number(parsed.total) || !input.empty() || parsed.total == 0 ||
      parsed.first > parsed.last || parsed.last >= parsed.total) return false;
  out = parsed;
  return true;
}
// The body must exactly match the advertised inclusive range; no speculative writes.
inline bool accept_content_range(const ContentRange& range, std::uint64_t committed,
                                 std::uint64_t declared_total, std::uint64_t body_bytes,
                                 std::uint64_t max_chunk = 4ULL * 1024 * 1024) noexcept {
  return declared_total != 0 && range.total == declared_total && range.first == committed &&
         body_bytes != 0 && body_bytes <= max_chunk && range.last - range.first == body_bytes - 1;
}
} // namespace uwp_files
