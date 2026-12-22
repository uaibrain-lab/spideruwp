// SPDX-License-Identifier: MIT
// Synthetic regression for pm4.h: packets built from their encodings.
#include "pm4.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace wos_pm4;

static void check(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAILED: %s\n", what);
    std::exit(1);
  }
}

namespace {
std::vector<std::uint8_t> mem(1 << 20);

std::uint32_t be(std::uint32_t a) {
  return (std::uint32_t(mem[a]) << 24) | (std::uint32_t(mem[a + 1]) << 16) |
         (std::uint32_t(mem[a + 2]) << 8) | mem[a + 3];
}
void put_be(std::uint32_t a, std::uint32_t v) {
  mem[a] = std::uint8_t(v >> 24);
  mem[a + 1] = std::uint8_t(v >> 16);
  mem[a + 2] = std::uint8_t(v >> 8);
  mem[a + 3] = std::uint8_t(v);
}
std::uint32_t t3(std::uint32_t op, std::uint32_t payload) {
  return (3u << 30) | ((payload - 1) << 16) | (op << 8);
}
std::uint32_t t0(std::uint32_t reg, std::uint32_t count) {
  return ((count - 1) << 16) | reg;
}

bool g_host = false;  // the bulk path over flat memory
Machine make() {
  Machine m;
  if (g_host) m.host_memory = &mem[0];
  m.read_be32 = be;
  m.load_raw32 = [](std::uint32_t a) { std::uint32_t v; std::memcpy(&v, &mem[a], 4); return v; };
  m.store_raw32 = [](std::uint32_t a, std::uint32_t v) { std::memcpy(&mem[a], &v, 4); };
  m.translate = [](std::uint32_t a) { return a; };
  return m;
}
}  // namespace

void run() {
  check(gpu_swap(0x11223344u, 2) == 0x44332211u, "8in32");
  check(gpu_swap(0x11223344u, 1) == 0x22114433u, "8in16");
  check(gpu_swap(0x11223344u, 3) == 0x33441122u, "16in32");

  // Buffer at 0x1000: type0 write of two regs, MEM_WRITE (8in32) of two
  // dwords, EVENT_WRITE_SHD fence, type2 filler, draw, swap.
  std::vector<std::uint32_t> cmds = {
      t0(0x2000, 2), 0xAAAA0001u, 0xAAAA0002u,
      t3(kMemWrite, 3), 0x8000u | 2u, 0x01020304u, 0x05060708u,
      t3(kEventWriteShd, 3), 0x00000000u, 0x9000u | 2u, 0x00000007u,
      0x80000000u,
      t3(kDrawIndx, 2), 0, 0,
      t3(kXeSwap, 1), 0,
  };
  for (std::size_t i = 0; i < cmds.size(); ++i) put_be(0x1000 + 4 * std::uint32_t(i), cmds[i]);
  Machine m = make();
  m.execute(0x1000, std::uint32_t(cmds.size()));
  check(m.regs[0x2000] == 0xAAAA0001u && m.regs[0x2001] == 0xAAAA0002u, "type0 regs");
  check(be(0x8000) == 0x01020304u && be(0x8004) == 0x05060708u, "mem write is BE for guest");
  check(be(0x9000) == 7u, "fence value visible to guest");
  check(m.stats.draws == 1 && m.stats.swaps == 1 && m.stats.bad == 0, "counters");

  // Fence with the counter bit uses the swap counter.
  put_be(0x2000, t3(kEventWriteShd, 3));
  put_be(0x2004, 0x80000000u);
  put_be(0x2008, 0x9004u | 2u);
  put_be(0x200C, 0xDEADu);
  m.execute(0x2000, 4);
  check(be(0x9004) == 1u, "swap counter fence");

  // Ring with wrap-around: ring of 8 dwords at 0x3000, packet straddles end.
  for (std::uint32_t i = 0; i < 8; ++i) put_be(0x3000 + 4 * i, 0x80000000u);  // fillers
  put_be(0x3000 + 4 * 6, t3(kMemWrite, 2));
  put_be(0x3000 + 4 * 7, 0xA000u | 2u);
  put_be(0x3000 + 4 * 0, 0x0BADF00Du);
  const std::uint32_t r = m.execute_ring(0x3000, 8, 6, 1);
  check(r == 1 && be(0xA000) == 0x0BADF00Du, "ring wrap");

  // A packet only partly published stays put: the read pointer never passes
  // the write pointer, and the rest runs once the CPU publishes it.
  put_be(0x3000 + 4 * 2, t3(kMemWrite, 2));
  put_be(0x3000 + 4 * 3, 0xA004u | 2u);
  put_be(0x3000 + 4 * 4, 0x600DF00Du);
  const std::uint32_t partial = m.execute_ring(0x3000, 8, 2, 4);
  check(partial == 2 && be(0xA004) != 0x600DF00Du && m.stats.partial_waits == 1, "partial packet waits");
  check(m.execute_ring(0x3000, 8, partial, 5) == 5 && be(0xA004) == 0x600DF00Du, "partial packet completes");

  // Conditional write and wait on memory already satisfied.
  put_be(0xB000, 5);
  put_be(0x4000, t3(kCondWrite, 6));
  put_be(0x4004, 0x110u | 3u);      // poll memory, write memory, func ==
  put_be(0x4008, 0xB000u | 2u);
  put_be(0x400C, 5);
  put_be(0x4010, 0xFFFFFFFFu);
  put_be(0x4014, 0xB004u | 2u);
  put_be(0x4018, 0x1234u);
  put_be(0x401C, t3(kWaitRegMem, 5));
  put_be(0x4020, 0x10u | 5u);       // memory, func >=
  put_be(0x4024, 0xB000u | 2u);
  put_be(0x4028, 5);
  put_be(0x402C, 0xFFFFFFFFu);
  put_be(0x4030, 0);
  m.execute(0x4000, 13);
  check(be(0xB004) == 0x1234u, "cond write");
  check(m.stats.waits == 1 && m.stats.wait_timeouts == 0, "wait satisfied");

  // Unsatisfied wait gives up when yield_wait says so.
  int yields = 0;
  m.yield_wait = [&] { return ++yields < 3; };
  put_be(0x4024, 0xB008u | 2u);
  m.execute(0x401C, 6);
  check(m.stats.wait_timeouts == 1 && yields == 3, "wait timeout");

  // Indirect buffer and interrupt.
  int irq = 0;
  std::uint32_t cpus_seen = 0;
  m.interrupt = [&](std::uint32_t src, std::uint32_t cpu) {
    irq += int(src);
    cpus_seen |= 1u << cpu;
  };
  put_be(0x5000, t3(kInterrupt, 1));
  put_be(0x5004, 0x14u);  // CPUs 2 and 4
  put_be(0x6000, t3(kIndirectBuffer, 2));
  put_be(0x6004, 0x5000u);
  put_be(0x6008, 2);
  m.execute(0x6000, 3);
  check(irq == 2 && cpus_seen == 0x14u && m.stats.indirect == 1, "indirect + interrupt per CPU");

  // Truncated packet is reported, not overrun.
  put_be(0x7000, t3(kMemWrite, 8));
  const auto bad = m.stats.bad;
  m.execute(0x7000, 3);
  check(m.stats.bad == bad + 1, "truncated packet");

  // Scratch registers mirror to memory only for the bits SCRATCH_UMSK enables.
  put_be(0xC000, 0);
  put_be(0xC004, 0);
  const std::vector<std::uint32_t> scratch = {
      t0(kScratchUmsk, 2), 0x1u, 0xC000u,          // UMSK = reg 0 only, ADDR
      t0(kScratchReg0, 2), 0x55u, 0x66u,           // REG0 mirrored, REG1 not
  };
  for (std::size_t i = 0; i < scratch.size(); ++i) put_be(0xD000 + 4 * std::uint32_t(i), scratch[i]);
  m.execute(0xD000, std::uint32_t(scratch.size()));
  check(be(0xC000) == 0x55u && be(0xC004) == 0u, "scratch writeback");
  check(m.regs[kScratchReg0 + 1] == 0x66u && m.stats.scratch_writebacks == 1, "scratch regs");

  // Unknown type-3 opcodes are counted by opcode.
  put_be(0xE000, t3(0x7Fu, 1));
  put_be(0xE004, 0);
  m.execute(0xE000, 2);
  check(m.stats.unknown_ops[0x7F] == 1, "unknown opcode histogram");

  // IM_LOAD binds microcode by address; IM_LOAD_IMMEDIATE carries it inline;
  // DRAW_INDX and DRAW_INDX_2 expose the draw initiator and index buffer.
  std::uint32_t seen_type = 9;
  m.on_shader_load = [&](std::uint32_t type) { seen_type = type; };
  Machine::DrawCall seen{};
  m.on_draw = [&] { seen = m.draw; };
  const std::uint32_t dma_init = (300u << 16) | (1u << 11) | (0u << 6) | 4u;  // 300 32-bit indices, tri list
  const std::uint32_t auto_init = (6u << 16) | (2u << 6) | 4u;
  const std::vector<std::uint32_t> shaders = {
      t3(kImLoad, 2), 0x00450000u | 1u, (0x40u << 16) | 24u,       // pixel shader, 24 dwords at 0x450000
      t3(kImLoadImmediate, 4), 0u, (0u << 16) | 2u, 0x11112222u, 0x33334444u,
      t3(kDrawIndx, 4), 0u, dma_init, 0x00460000u, 0x4000012Cu,
  };
  for (std::size_t i = 0; i < shaders.size(); ++i) put_be(0xF000 + 4 * std::uint32_t(i), shaders[i]);
  m.execute(0xF000, std::uint32_t(shaders.size()));
  check(m.shader[1].address == 0x00450000u && m.shader[1].start == 0x40u && m.shader[1].dwords == 24u,
        "IM_LOAD binding");
  check(m.shader[0].address == 0 && m.shader[0].inline_code.size() == 2 &&
            m.shader[0].inline_code[1] == 0x33334444u && seen_type == 0,
        "IM_LOAD_IMMEDIATE binding");
  check(seen.initiator == dma_init && seen.index_base == 0x00460000u && seen.index_size == 0x4000012Cu,
        "DRAW_INDX index buffer");
  put_be(0xF800, t3(kDrawIndx2, 1));
  put_be(0xF804, auto_init);
  m.execute(0xF800, 2);
  check(seen.initiator == auto_init && seen.index_base == 0 && m.stats.shader_loads == 2, "DRAW_INDX_2 auto");

  // Predicated packets run only when bin select and bin mask share a bit.
  const std::vector<std::uint32_t> bins = {
      t3(kSetBinMaskLo, 1), 0x1u, t3(kSetBinMaskHi, 1), 0x0u,
      t3(kSetBinSelectLo, 1), 0x2u, t3(kSetBinSelectHi, 1), 0x0u,
      t3(kSetConstant2, 2) | 1u, 0x2100u, 0x11u,   // predicated: skipped (0x1 & 0x2 == 0)
      t3(kSetBinSelectLo, 1), 0x1u,
      t3(kSetConstant2, 2) | 1u, 0x2101u, 0x22u,   // predicated: runs
      t3(kSetConstant2, 2), 0x2102u, 0x33u,        // not predicated: runs
  };
  for (std::size_t i = 0; i < bins.size(); ++i) put_be(0xF900 + 4 * std::uint32_t(i), bins[i]);
  m.execute(0xF900, std::uint32_t(bins.size()));
  check(m.regs[0x2100] == 0 && m.regs[0x2101] == 0x22u && m.regs[0x2102] == 0x33u && m.stats.predicated_skips == 1,
        "predicated tiling");

  // EVENT_WRITE_EXT writes screen extents as big-endian u16s (whole screen).
  put_be(0xFA00, t3(kEventWriteExt, 2));
  put_be(0xFA04, 0);
  put_be(0xFA08, 0xB000u | 1u);
  m.execute(0xFA00, 3);
  check(be(0xB000) == 0x00000400u && be(0xB004) == 0x00000400u && be(0xB008) == 0x00000001u &&
            m.stats.extents == 1,
        "screen extents");
}

int main() {
  run();
  std::fill(mem.begin(), mem.end(), std::uint8_t(0));
  g_host = true;
  run();
  std::puts("PM4_OK");
  return 0;
}
