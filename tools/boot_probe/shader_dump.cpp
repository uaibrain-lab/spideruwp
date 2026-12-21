// SPDX-License-Identifier: MIT
// Finds Xbox 360 shader containers (the D3D9-style blobs a title hands to
// CreateVertexShader/CreatePixelShader: big-endian header with flags
// 0x102A11xx, virtual and physical sizes, two zero words at +0x1C/+0x20) in
// guest memory and writes each distinct one to a directory, for an offline
// shader translator. Game-agnostic. WOS_DUMP_SHADERS=dir turns it on; it runs
// WOS_DUMP_SHADERS_AT seconds after start (default 120) and again in the
// final report. The files are the title's own data: keep them private.
#include "wos_import_log.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <set>
#include <string>
#include <thread>

namespace {
std::uint8_t* g_shader_base = nullptr;
std::mutex g_shader_m;
std::set<std::uint64_t> g_seen;

std::uint32_t be32(const std::uint8_t* p) {
  return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) | p[3];
}
std::uint64_t fnv1a(const std::uint8_t* p, std::size_t n) {
  std::uint64_t h = 1469598103934665603ull;
  for (std::size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 1099511628211ull;
  return h;
}

void scan(const char* dir) {
  std::lock_guard<std::mutex> lock(g_shader_m);
  static const std::uint32_t kRanges[][2] = {
      {0x40000000u, 0x70000000u}, {0x82000000u, 0x83000000u}, {0xA0000000u, 0xC0000000u}};
  unsigned found = 0, written = 0;
  for (const auto& r : kRanges) {
    for (std::uint64_t a = r[0]; a + 36 <= r[1]; a += 4) {
      const std::uint8_t* p = g_shader_base + a;
      if (p[0] != 0x10 || p[1] != 0x2A || p[2] != 0x11) continue;
      const std::uint32_t vsize = be32(p + 4), psize = be32(p + 8);
      if (be32(p + 0x1C) || be32(p + 0x20)) continue;
      const std::uint64_t size = std::uint64_t(vsize) + psize;
      if (size < 36 || size > 0x100000 || a + size > r[1]) continue;
      ++found;
      const std::uint64_t h = fnv1a(p, size);
      if (!g_seen.insert(h).second) continue;
      char path[512];
      std::snprintf(path, sizeof path, "%s/%016llx.bin", dir, static_cast<unsigned long long>(h));
      if (FILE* f = std::fopen(path, "wb")) {
        std::fwrite(p, 1, size, f);
        std::fclose(f);
        ++written;
      }
      a += (size & ~3ull) - 4;
    }
  }
  std::fprintf(stderr, "shaders: %u containers in memory, %u new written to %s (%zu distinct so far)\n", found,
               written, dir, g_seen.size());
}
}  // namespace

void wos_shader_dump_start(unsigned char* base) {
  g_shader_base = base;
  const char* dir = std::getenv("WOS_DUMP_SHADERS");
  if (!dir || !*dir) return;
  const char* at = std::getenv("WOS_DUMP_SHADERS_AT");
  const unsigned seconds = at ? static_cast<unsigned>(std::atoi(at)) : 120u;
  std::thread([dir, seconds] {
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    scan(dir);
  }).detach();
}

void wos_shader_dump_report() {
  const char* dir = std::getenv("WOS_DUMP_SHADERS");
  if (dir && *dir && g_shader_base) scan(dir);
}
