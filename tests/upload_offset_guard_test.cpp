// SPDX-License-Identifier: MIT
#include "../src/uwp/files/upload_offset_guard.h"
#include <cstdlib>
#include <cstdint>
#include <iostream>
using namespace uwp_files;
static void check(bool ok) { if (!ok) std::exit(1); }
int main() {
  constexpr std::uint64_t big = 6ULL * 1024 * 1024 * 1024;
  check(validate_chunk({big, 0, 0, 4ULL*1024*1024}) == ChunkError::ok);
  check(validate_chunk({big, big-1, big-1, 1}) == ChunkError::ok);
  check(validate_chunk({big, 1, 0, 1}) == ChunkError::offset_mismatch);
  check(validate_chunk({big, big, big, 1}) == ChunkError::exceeds_total);
  check(validate_chunk({0, 0, 0, 1}) == ChunkError::invalid_total);
  check(validate_chunk({big, 0, 0, 0}) == ChunkError::invalid_chunk);
  check(validate_chunk({big, 0, 0, 4194305}) == ChunkError::invalid_chunk);
  check(validate_chunk({UINT64_MAX, UINT64_MAX, UINT64_MAX, 1}) == ChunkError::overflow);
  check(validate_chunk({big, big+1, big+1, 1}) == ChunkError::exceeds_total);
  std::cout << "UPLOAD_OFFSET_GUARD_OK\n";
}
