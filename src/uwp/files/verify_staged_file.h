// SPDX-License-Identifier: MIT
// Bounded verification of an already-closed staging file. Not an AppContainer path-security adapter.
#pragma once
#include "sha256_stream.h"
#include <array>
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>
namespace uwp_files {
enum class FileHashError { ok, invalid_expected_size, open_failed, read_failed, size_mismatch, digest_mismatch };
inline FileHashError verify_staged_file(const std::string& path, std::uint64_t expected_size,
                                        const std::array<std::uint8_t,32>& expected_digest) {
  if (!expected_size) return FileHashError::invalid_expected_size;
  std::ifstream in(path, std::ios::binary);
  if (!in) return FileHashError::open_failed;
  Sha256Stream hash;
  std::array<char, 64 * 1024> buffer{};
  std::uint64_t total = 0;
  while (in) {
    in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const auto n = in.gcount();
    if (n < 0 || in.bad()) return FileHashError::read_failed;
    if (n == 0) break;
    const auto amount = static_cast<std::uint64_t>(n);
    if (amount > expected_size - total) return FileHashError::size_mismatch;
    if (!hash.update(buffer.data(), static_cast<std::size_t>(n))) return FileHashError::read_failed;
    total += amount;
  }
  if (total != expected_size) return FileHashError::size_mismatch;
  std::array<std::uint8_t,32> actual{};
  if (!hash.finish(actual)) return FileHashError::read_failed;
  unsigned diff = 0;
  for (std::size_t i=0;i<actual.size();++i) diff |= actual[i] ^ expected_digest[i];
  return diff ? FileHashError::digest_mismatch : FileHashError::ok;
}
} // namespace uwp_files
