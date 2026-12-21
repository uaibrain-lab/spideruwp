// SPDX-License-Identifier: MIT
// Synthetic regression for wcap.h: a capture written and read back.
#define _CRT_SECURE_NO_WARNINGS  // std::fopen in wcap.h (MSVC)
#include "wcap.h"

#include "../render/replay_common.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

static void check(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAILED: %s\n", what);
    std::exit(1);
  }
}

int main() {
  const char* path = "wcap_test.wcap";
  std::vector<std::uint32_t> regs(wcap::kRegCount, 0);
  regs[0x2180] = 0x00100000u;
  const std::vector<std::uint8_t> code = {0x00, 0x01, 0x02, 0x03, 0x10, 0x11, 0x12, 0x13};
  auto record = [&](wcap::Writer& w) {
    w.regs(regs.data());
    w.shader(0, 0x4000u, code);
    w.shader(1, 0x5000u, code);
    w.memory(0x8000u, std::vector<std::uint8_t>(64, 0xAB));
    const std::uint32_t call[8] = {0x01000004u, 0x8000u, 4u, 0, 0, 1, 0, 0};
    w.draw(call, {{0x2181u, 0x300u}});
  };
  std::vector<std::uint8_t> in_memory;
  {
    wcap::Writer w;
    w.open_memory(7, 0x1000u);
    record(w);
    w.close();
    in_memory = w.take();
  }
  {
    wcap::Writer w;
    check(w.open(path, 7, 0x1000u), "open");
    w.regs(regs.data());
    check(w.shader(0, 0x4000u, code) == 0, "first shader id");
    check(w.shader(0, 0x4000u, code) == 0, "same shader reuses its id");
    check(w.shader(1, 0x5000u, code) == 1, "second shader id");
    const std::vector<std::uint8_t> block(64, 0xAB);
    w.memory(0x8000u, block);
    w.memory(0x8000u, block);  // written once
    check(w.mem_bytes() == 64, "memory dedupe");
    const std::uint32_t call[8] = {0x01000004u, 0x8000u, 4u, 0, 0, 1, 0, 0};
    w.draw(call, {{0x2181u, 0x300u}});
    check(w.draws() == 1 && w.shaders() == 2, "counts");
    // Reopening starts a new frame: ids, memory and counts start over.
    check(w.open("wcap_test2.wcap", 8, 0x1000u), "reopen");
    check(w.shader(1, 0x5000u, code) == 0 && w.mem_bytes() == 0 && w.draws() == 0, "reopen resets");
    w.close();
    std::remove("wcap_test2.wcap");
  }
  std::FILE* f = std::fopen(path, "rb");
  check(f != nullptr, "reopen");
  std::vector<std::uint8_t> d;
  for (int c; (c = std::fgetc(f)) != EOF;) d.push_back(std::uint8_t(c));
  std::fclose(f);
  std::remove(path);
  auto u32 = [&](std::size_t at) {
    return std::uint32_t(d[at]) | std::uint32_t(d[at + 1]) << 8 | std::uint32_t(d[at + 2]) << 16 |
           std::uint32_t(d[at + 3]) << 24;
  };
  check(d.size() > 16 && d[0] == 'W' && d[3] == 'P' && u32(4) == 1 && u32(8) == 7, "header");
  std::size_t at = 16;
  std::vector<std::uint32_t> tags;
  while (at + 8 <= d.size()) {
    tags.push_back(u32(at));
    at += 8 + u32(at + 4);
  }
  check(at == d.size(), "chunk sizes add up");
  const std::vector<std::uint32_t> want = {wcap::kRegs, wcap::kShader, wcap::kShader, wcap::kMem, wcap::kDraw,
                                           wcap::kEnd};
  check(tags == want, "chunk order");
  check(in_memory == d, "recording to memory gives the same bytes as to a file");
  // The replay side reads it back.
  wos_replay::Capture cap;
  check(wos_replay::parse_capture(in_memory, cap, false), "parse");
  check(cap.frame == 7 && cap.front == 0x1000u && cap.regs0[0x2180] == 0x00100000u, "parsed header and registers");
  check(cap.shaders.size() == 2 && cap.shaders[1].type == 1 && cap.shaders[1].address == 0x5000u &&
            cap.shaders[1].code == code,
        "parsed shaders");
  check(cap.blocks.size() == 1 && cap.blocks[0].address == 0x8000u && cap.blocks[0].size == 64 &&
            cap.bytes[cap.blocks[0].at] == 0xAB,
        "parsed memory block");
  check(cap.draws.size() == 1 && cap.draws[0].ps == 1 && cap.draws[0].changes.size() == 1 &&
            cap.draws[0].changes[0].second == 0x300u,
        "parsed draw");
  std::puts("WCAP_OK");
  return 0;
}
