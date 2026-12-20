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
  const auto before_reads = reads, before_writes = writes;
  check(pump_upload_chunk(chunk, reader, writer, committed, [] { return true; }) == PumpResult::cancelled);
  check(committed == 0 && reads == before_reads && writes == before_writes);
  std::size_t polls = 0;
  check(pump_upload_chunk(chunk, reader, writer, committed,
        [&] { return ++polls == 3; }) == PumpResult::cancelled);
  // Polls: before read 1, before write 1, then before read 2 (cancels there).
  check(committed == 65536 && reads == before_reads + 1 && writes == before_writes + 1);
  // Cancellation between read and write must not write the just-read buffer.
  polls = 0;
  const auto writes_before = writes;
  check(pump_upload_chunk(chunk, reader, writer, committed,
        [&] { return ++polls == 2; }) == PumpResult::cancelled);
  check(committed == 0 && writes == writes_before);
  std::puts("UPLOAD_CHUNK_PUMP_OK");
}
