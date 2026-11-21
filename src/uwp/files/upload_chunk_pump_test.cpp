// SPDX-License-Identifier: MIT
#include "upload_chunk_pump.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
using namespace uwp_files;
static void check(bool ok) { if (!ok) std::abort(); }
int main() {
  std::uint64_t committed = 99;
  std::size_t reads = 0, writes = 0;
  const ChunkAdmission chunk{5ull * 1024 * 1024 * 1024, 131073, 6ull * 1024 * 1024 * 1024};
  auto reader = [&](unsigned char* dst, std::size_t n) -> std::size_t {
    ++reads; for (std::size_t i = 0; i < n; ++i) dst[i] = 0x5a; return n;
  };
  auto writer = [&](const unsigned char* src, std::size_t n) {
    ++writes; for (std::size_t i = 0; i < n; ++i) if (src[i] != 0x5a) return false;
    return true;
  };
  check(pump_upload_chunk(chunk, reader, writer, committed) == PumpResult::ok);
  check(committed == chunk.length && reads == 3 && writes == 3);
  check(pump_upload_chunk({0, 4194305, 4194305}, reader, writer, committed) == PumpResult::rejected);
  check(committed == 0);
  check(pump_upload_chunk({0, 7, 7}, [](unsigned char*, std::size_t) { return std::size_t{6}; }, writer, committed) == PumpResult::read_failure);
  check(committed == 0);
  check(pump_upload_chunk({0, 7, 7}, reader, [](const unsigned char*, std::size_t) { return false; }, committed) == PumpResult::write_failure);
  check(committed == 0);
  std::puts("UPLOAD_CHUNK_PUMP_OK");
}
