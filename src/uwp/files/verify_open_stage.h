// SPDX-License-Identifier: MIT
#pragma once
// Bounded SHA-256 verifier for an ALREADY OPEN, locked staging file/handle.
// The reader must return bytes [0..capacity] or a negative value on I/O failure.
// It must read sequentially from byte zero, and remain the same file throughout.
// No path handling, authentication, promotion, or recovery is implemented here.
#include "sha256_stream.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace uwp_files {
enum class OpenStageVerifyError {
  ok, invalid_total, truncated, excess_bytes, read_failed, digest_mismatch
};

template <class Reader>
OpenStageVerifyError verify_open_stage(Reader& reader, std::uint64_t expected_bytes,
      const std::array<std::uint8_t, 32>& expected_sha256) noexcept {
  if (!expected_bytes) return OpenStageVerifyError::invalid_total;
  Sha256Stream sha;
  std::array<std::uint8_t, 64 * 1024> block{};
  std::uint64_t consumed = 0;
  while (consumed < expected_bytes) {
    const auto request = static_cast<std::size_t>(
        std::min<std::uint64_t>(expected_bytes - consumed, block.size()));
    const std::int64_t got = reader.read(block.data(), request);
    if (got < 0 || static_cast<std::uint64_t>(got) > request)
      return OpenStageVerifyError::read_failed;
    if (!got) return OpenStageVerifyError::truncated;
    if (!sha.update(block.data(), static_cast<std::size_t>(got)))
      return OpenStageVerifyError::read_failed;
    consumed += static_cast<std::uint64_t>(got);
  }
  // An exact size match must not silently accept additional trailing bytes.
  std::uint8_t trailing = 0;
  const std::int64_t extra = reader.read(&trailing, 1);
  if (extra < 0 || extra > 1) return OpenStageVerifyError::read_failed;
  if (extra != 0) return OpenStageVerifyError::excess_bytes;
  std::array<std::uint8_t, 32> actual{};
  if (!sha.finish(actual)) return OpenStageVerifyError::read_failed;
  unsigned different = 0;
  for (std::size_t i = 0; i < actual.size(); ++i)
    different |= static_cast<unsigned>(actual[i] ^ expected_sha256[i]);
  return different ? OpenStageVerifyError::digest_mismatch : OpenStageVerifyError::ok;
}
} // namespace uwp_files
