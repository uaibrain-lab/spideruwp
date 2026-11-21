// SPDX-License-Identifier: MIT
#include "upload_chunk_gate.h"
#include <cstdio>
#include <cstdlib>
using namespace uwp_files;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "CHECK failed at %d\n", __LINE__); std::abort(); } } while (0)
int main() {
  ChunkAdmission a{99,99,99};
  constexpr std::uint64_t total = 6ULL * 1024 * 1024 * 1024;
  CHECK(preflight_chunk("4", "bytes 0-3/6442450944", false, false, 0, total, a) == ChunkPreflight::ok);
  CHECK(a.offset == 0 && a.length == 4 && a.total == total);
  CHECK(preflight_chunk("4", "bytes 4-7/6442450944", false, false, 0, total, a) == ChunkPreflight::range);
  CHECK(preflight_chunk("4", "bytes 0-4/6442450944", false, false, 0, total, a) == ChunkPreflight::range);
  CHECK(preflight_chunk("4", "bytes 0-3/6442450943", false, false, 0, total, a) == ChunkPreflight::range);
  CHECK(preflight_chunk("4", "bytes 0-3/6442450944", true, false, 0, total, a) == ChunkPreflight::framing);
  CHECK(preflight_chunk("4", "bytes 0-3/6442450944", false, true, 0, total, a) == ChunkPreflight::framing);
  CHECK(preflight_chunk("4194305", "bytes 0-4194304/6442450944", false, false, 0, total, a) == ChunkPreflight::framing);
  CHECK(preflight_chunk("18446744073709551616", "bytes 0-3/6442450944", false, false, 0, total, a) == ChunkPreflight::framing);
  CHECK(preflight_chunk("4", "bytes 0-3/6442450944", false, false, total, total, a) == ChunkPreflight::range);
  CHECK(a.offset == 0 && a.length == 4 && a.total == total);
  std::puts("UPLOAD_CHUNK_GATE_TEST_OK");
}
