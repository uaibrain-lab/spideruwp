// SPDX-License-Identifier: MIT
// Backend-neutral parts of the WCAP1 replay: the capture format, the Xenos
// registers the replay reads, and the constant block the translated shaders
// expect (WosState, see wos_xenos_common.hlsli). Shared by the Vulkan replay
// (wcap_replay.cpp) and the Direct3D 12 one (wcap_replay_d3d12.cpp).
#pragma once
#include <cstdint>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

#if defined(_MSC_VER)
#include <stdlib.h>
#define WOS_BSWAP32(x) _byteswap_ulong(x)
#else
#define WOS_BSWAP32(x) __builtin_bswap32(x)
#endif

namespace wos_replay {

constexpr std::uint32_t kMemorySize = 512u << 20;
constexpr std::uint32_t kRegCount = 0x10000;

// Registers (Xenos register file indices).
enum : std::uint32_t {
  RB_SURFACE_INFO = 0x2000, RB_COLOR_INFO = 0x2001, RB_DEPTH_INFO = 0x2002, RB_COLOR1_INFO = 0x2003,
  PA_SC_SCREEN_SCISSOR_TL = 0x200E, PA_SC_SCREEN_SCISSOR_BR = 0x200F,
  PA_SC_WINDOW_OFFSET = 0x2080, PA_SC_WINDOW_SCISSOR_TL = 0x2081, PA_SC_WINDOW_SCISSOR_BR = 0x2082,
  SQ_PROGRAM_CNTL = 0x2180, SQ_CONTEXT_MISC = 0x2181,
  VGT_INDX_OFFSET = 0x2102, VGT_MULTI_PRIM_IB_RESET_INDX = 0x2103, RB_COLOR_MASK = 0x2104,
  RB_BLEND_RED = 0x2105, RB_ALPHA_REF = 0x210E, PA_CL_VPORT_XSCALE = 0x210F,
  RB_DEPTHCONTROL = 0x2200, RB_BLENDCONTROL0 = 0x2201, RB_COLORCONTROL = 0x2202,
  PA_SU_VTX_CNTL = 0x2302,
  PA_SU_SC_MODE_CNTL = 0x2205, PA_CL_VTE_CNTL = 0x2206, RB_MODECONTROL = 0x2208,
  RB_COPY_CONTROL = 0x2318, RB_COPY_DEST_BASE = 0x2319, RB_COPY_DEST_PITCH = 0x231A,
  RB_COPY_DEST_INFO = 0x231B, RB_DEPTH_CLEAR = 0x231D, RB_COLOR_CLEAR = 0x231E,
  ALU_CONSTANTS = 0x4000, FETCH_CONSTANTS = 0x4800, BOOL_CONSTANTS = 0x4900, LOOP_CONSTANTS = 0x4908,
};

inline float as_float(std::uint32_t v) {
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}

inline std::uint32_t gpu_swap(std::uint32_t v, std::uint32_t endian) {
  switch (endian & 3u) {
    case 1: return ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);
    case 2: return WOS_BSWAP32(v);
    case 3: return (v << 16) | (v >> 16);
    default: return v;
  }
}

// ---- Capture ------------------------------------------------------------------
// The registers a draw changed, where they lie in Capture::bytes.
struct Change {
  std::uint32_t first, second;  // register, value
};
struct Changes {
  const Change* at = nullptr;
  std::size_t n = 0;
  const Change* begin() const { return at; }
  const Change* end() const { return at + n; }
  std::size_t size() const { return n; }
  const Change& operator[](std::size_t i) const { return at[i]; }
};

struct Draw {
  std::uint32_t initiator = 0, index_base = 0, index_size = 0, immediate = 0;
  std::uint32_t vs = 0, ps = 0, vs_start = 0, ps_start = 0;
  Changes changes;
};

// A shader the capture recorded: its type (0 vertex, 1 pixel), address and
// big-endian microcode.
struct CapShader {
  std::uint32_t type = 0, address = 0;
  std::vector<std::uint8_t> code;
};

// A block of guest memory the frame read, as `bytes[at .. at + size)`.
struct Block {
  std::uint32_t address = 0, size = 0;
  std::size_t at = 0;
};

struct Capture {
  std::uint32_t frame = 0, front = 0;
  std::vector<std::uint32_t> regs0;
  std::vector<std::uint8_t> bytes;    // the whole capture, which blocks point into
  std::vector<Block> blocks;          // in the order they were recorded
  std::map<std::uint32_t, CapShader> shaders;
  std::vector<std::uint8_t> memory;   // guest physical memory as the frame left it (optional)
  std::vector<Draw> draws;
};

// Reads a WCAP1 capture from memory. With fill_memory the blocks are also laid
// out in `memory` (512 MB), as the Vulkan replay reads it.
inline bool parse_capture(std::vector<std::uint8_t> d, Capture& cap, bool fill_memory = true) {
  if (d.size() < 16 || std::memcmp(d.data(), "WCAP", 4) != 0) return false;
  auto u32 = [&](std::size_t at) {
    std::uint32_t v;
    std::memcpy(&v, &d[at], 4);
    return v;
  };
  cap.frame = u32(8);
  cap.front = u32(12);
  cap.blocks.clear();
  cap.shaders.clear();
  cap.draws.clear();
  std::size_t at = 16;
  while (at + 8 <= d.size()) {
    const std::uint32_t tag = u32(at), n = u32(at + 4);
    const std::size_t body = at + 8;
    at = body + n;
    if (at > d.size()) return false;
    if (std::memcmp(&tag, "REGS", 4) == 0) {
      cap.regs0.resize(kRegCount);
      std::memcpy(cap.regs0.data(), &d[body], kRegCount * 4);
    } else if (std::memcmp(&tag, "SHDR", 4) == 0 && n >= 16) {
      CapShader sh;
      sh.type = u32(body + 4);
      sh.address = u32(body + 8);
      const std::size_t bytes = std::min<std::size_t>(std::size_t(u32(body + 12)) * 4, n - 16);
      sh.code.assign(d.begin() + std::ptrdiff_t(body + 16), d.begin() + std::ptrdiff_t(body + 16 + bytes));
      cap.shaders[u32(body)] = std::move(sh);
    } else if (std::memcmp(&tag, "MEM ", 4) == 0 && n >= 8) {
      Block b;
      b.address = u32(body) & 0x1FFFFFFFu;
      b.size = std::min<std::uint32_t>(u32(body + 4), n - 8);
      b.at = body + 8;
      if (std::uint64_t(b.address) + b.size <= kMemorySize) cap.blocks.push_back(b);
    } else if (std::memcmp(&tag, "DRAW", 4) == 0) {
      Draw dr;
      dr.initiator = u32(body);
      dr.index_base = u32(body + 4);
      dr.index_size = u32(body + 8);
      dr.immediate = u32(body + 12);
      dr.vs = u32(body + 16);
      dr.ps = u32(body + 20);
      dr.vs_start = u32(body + 24);
      dr.ps_start = u32(body + 28);
      const std::uint32_t count = u32(body + 32);
      if (n < 36 || count > (n - 36) / 8) return false;
      // Records are whole words, and moving `d` into cap.bytes keeps its storage.
      dr.changes = {reinterpret_cast<const Change*>(d.data() + body + 36), count};
      cap.draws.push_back(std::move(dr));
    } else if (std::memcmp(&tag, "END ", 4) == 0) {
      break;
    }
  }
  cap.bytes = std::move(d);
  if (fill_memory) {
    cap.memory.assign(kMemorySize, 0);
    for (const Block& b : cap.blocks) std::memcpy(&cap.memory[b.address], &cap.bytes[b.at], b.size);
  }
  return cap.regs0.size() == kRegCount;
}

inline std::vector<std::uint8_t> read_file(const std::string& path) {
  std::vector<std::uint8_t> v;
  std::FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return v;
  std::fseek(f, 0, SEEK_END);
  v.resize(std::size_t(std::ftell(f)));
  std::fseek(f, 0, SEEK_SET);
  if (std::fread(v.data(), 1, v.size(), f) != v.size()) v.clear();
  std::fclose(f);
  return v;
}

inline bool load_capture(const char* path, Capture& cap, bool fill_memory = true) {
  std::vector<std::uint8_t> d = read_file(path);
  return !d.empty() && parse_capture(std::move(d), cap, fill_memory);
}

inline std::int32_t sign15(std::uint32_t v) { return (v & 0x4000u) ? std::int32_t(v) - 0x8000 : std::int32_t(v); }

inline std::uint32_t edram_format(std::uint32_t fmt) {
  switch (fmt) {
    case 1: return 0;   // 8_8_8_8_GAMMA
    case 10: return 2;  // 2_10_10_10_AS_10_10_10_10
    case 12: return 3;  // 2_10_10_10_FLOAT_AS_16_16_16_16
    default: return fmt;
  }
}

struct WosState {
  std::uint32_t fetch[192];
  std::int32_t loops[32][4];
  std::uint32_t bools[8];
  float half_pixel[2];
  float alpha_threshold;
  std::uint32_t spec;
  float vertex_index_offset;
  float pixel_shrink;  // 1 - 1 / scale of the target
  std::uint32_t pad[2];
  float pos_scale[4];
  float pos_offset[4];
};
static_assert(sizeof(WosState) == 1376, "WosState layout");

}  // namespace wos_replay
