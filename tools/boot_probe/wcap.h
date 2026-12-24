// SPDX-License-Identifier: MIT
// WCAP1: a capture of one frame of Xenos GPU work, so a renderer can be built
// and tested offline. The file holds the register file at the start of the
// frame, then one record per draw (register changes since the previous draw,
// the draw call, the bound shaders) and the guest memory those draws read
// (shader microcode, index and vertex buffers, textures).
//
// A capture is made from the game the user owns and holds its data. It is a
// private file: never commit one.
//
// Layout (all integers little endian):
//   "WCAP" u32 version(1) u32 frame u32 front_buffer
//   chunks: u32 tag, u32 payload bytes, payload
//     'REGS'  u32[0x10000] register file at frame start
//     'SHDR'  u32 id, u32 type (0 vs, 1 ps), u32 gpu address (0 inline), u32 dwords,
//             microcode as big-endian dwords (guest byte order)
//     'MEM '  u32 gpu address, u32 bytes, raw guest bytes
//     'DRAW'  u32 initiator, u32 index_base, u32 index_size, u32 immediate,
//             u32 vs_id, u32 ps_id, u32 vs_start, u32 ps_start,
//             u32 n, n * (u32 register, u32 value) changed since the last draw
//     'END '  empty
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace wcap {

constexpr std::uint32_t tag(const char (&s)[5]) {
  return std::uint32_t(std::uint8_t(s[0])) | std::uint32_t(std::uint8_t(s[1])) << 8 |
         std::uint32_t(std::uint8_t(s[2])) << 16 | std::uint32_t(std::uint8_t(s[3])) << 24;
}
constexpr std::uint32_t kRegs = tag("REGS"), kShader = tag("SHDR"), kMem = tag("MEM "),
                        kDraw = tag("DRAW"), kEnd = tag("END ");
constexpr std::uint32_t kRegCount = 0x10000;

inline std::uint64_t fnv1a(const std::uint8_t* p, std::size_t n) {
  std::uint64_t h = 1469598103934665603ull;
  for (std::size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 1099511628211ull;
  return h;
}

// A fast 64-bit hash (8 bytes a step) for telling blocks apart.
inline std::uint64_t hash64(const std::uint8_t* p, std::size_t n) {
  std::uint64_t h = 0x9E3779B97F4A7C15ull ^ n;
  std::size_t i = 0;
  for (; i + 8 <= n; i += 8) {
    std::uint64_t w;
    std::memcpy(&w, p + i, 8);
    h = (h ^ (w * 0xBF58476D1CE4E5B9ull)) * 0x94D049BB133111EBull;
    h ^= h >> 29;
  }
  for (; i < n; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
  return h ^ (h >> 32);
}

// Hash of one 4 KB page, four lanes at once (the recorder hashes every page a
// frame reads, tens of MB). Only for comparing a page with its earlier self.
inline std::uint64_t hash_page(const std::uint8_t* p) {
  constexpr std::uint64_t k = 0x94D049BB133111EBull;
  std::uint64_t a = 0x9E3779B97F4A7C15ull, b = 0x632BE59BD9B4E019ull, c = 0x8CB92BA72F3D8DD7ull,
                d = 0xD6E8FEB86659FD93ull;
  for (std::size_t i = 0; i < 4096; i += 32) {
    std::uint64_t w[4];
    std::memcpy(w, p + i, 32);
    a = (a ^ w[0]) * k;
    b = (b ^ w[1]) * k;
    c = (c ^ w[2]) * k;
    d = (d ^ w[3]) * k;
    a ^= a >> 32;
    b ^= b >> 32;
    c ^= c >> 32;
    d ^= d >> 32;
  }
  std::uint64_t h = a;
  for (std::uint64_t x : {b, c, d}) {
    h = (h ^ x) * k;
    h ^= h >> 31;
  }
  return h | 1u;  // never 0: 0 means "page not known"
}

class Writer {
 public:
  bool open(const std::string& path, std::uint32_t frame, std::uint32_t front) {
    close();
    f_ = std::fopen(path.c_str(), "wb");
    if (!f_) return false;
    start(frame, front);
    return true;
  }
  // Records into memory instead of a file; close() then take() hands the bytes over.
  // `spare`: an earlier frame nobody needs, to write over.
  void open_memory(std::uint32_t frame, std::uint32_t front, std::vector<std::uint8_t> spare = {}) {
    close();
    in_memory_ = true;
    if (spare.capacity() <= (32u << 20)) buf_ = std::move(spare);  // (a loading screen's may be huge)
    buf_.clear();
    start(frame, front);
  }
  bool is_open() const { return f_ != nullptr || in_memory_; }
  std::vector<std::uint8_t> take() { return std::move(buf_); }

  void regs(const std::uint32_t* r) {
    head(kRegs, kRegCount * 4);
    put(r, 4 * kRegCount);
  }

  // Returns the id of this microcode, writing it once per distinct content.
  std::uint32_t shader(std::uint32_t type, std::uint32_t address, const std::vector<std::uint8_t>& be_code) {
    return shader(type, address, be_code, hash64(be_code.data(), be_code.size()));
  }
  // The same for a caller that remembers hash64 of the code.
  std::uint32_t shader(std::uint32_t type, std::uint32_t address, const std::vector<std::uint8_t>& be_code,
                       std::uint64_t hash) {
    const auto key = std::make_tuple(type, address, hash);
    auto it = shaders_.find(key);
    if (it != shaders_.end()) return it->second;
    const std::uint32_t id = std::uint32_t(shaders_.size());
    shaders_[key] = id;
    head(kShader, 16 + std::uint32_t(be_code.size()));
    u32(id);
    u32(type);
    u32(address);
    u32(std::uint32_t(be_code.size() / 4));
    put(be_code.data(), be_code.size());
    return id;
  }

  // Writes a block of guest memory unless the same bytes at the same place were written.
  void memory(std::uint32_t address, const std::vector<std::uint8_t>& bytes) {
    if (bytes.empty()) return;
    const auto key = std::make_tuple(address, std::uint32_t(bytes.size()), hash64(bytes.data(), bytes.size()));
    if (!blocks_.insert(key).second) return;
    head(kMem, 8 + std::uint32_t(bytes.size()));
    u32(address);
    u32(std::uint32_t(bytes.size()));
    put(bytes.data(), bytes.size());
    mem_bytes_ += bytes.size();
  }

  // The same without looking for duplicates, for a caller that knows the block
  // is new. Returns where its bytes are when recording into memory.
  const std::uint8_t* memory_run(std::uint32_t address, const std::uint8_t* bytes, std::uint32_t size) {
    head(kMem, 8 + size);
    u32(address);
    u32(size);
    put(bytes, size);
    mem_bytes_ += size;
    return in_memory_ ? buf_.data() + (buf_.size() - size) : nullptr;
  }

  void draw(const std::uint32_t call[8], const std::vector<std::pair<std::uint32_t, std::uint32_t>>& changed) {
    static_assert(sizeof(changed[0]) == 8, "written as it is");
    head(kDraw, 36 + 8 * std::uint32_t(changed.size()));
    put(call, 32);
    u32(std::uint32_t(changed.size()));
    if (!changed.empty()) put(changed.data(), 8 * changed.size());
    ++draws_;
  }

  void close() {
    if (!is_open()) return;
    head(kEnd, 0);
    if (f_) std::fclose(f_);
    f_ = nullptr;
    in_memory_ = false;
  }
  ~Writer() { close(); }

  std::uint64_t mem_bytes() const { return mem_bytes_; }
  std::uint32_t draws() const { return draws_; }
  std::size_t shaders() const { return shaders_.size(); }

 private:
  void start(std::uint32_t frame, std::uint32_t front) {
    shaders_.clear();  // a writer can record one frame after another
    blocks_.clear();
    mem_bytes_ = 0;
    draws_ = 0;
    put("WCAP", 4);
    u32(1);
    u32(frame);
    u32(front);
  }
  void put(const void* p, std::size_t n) {
    if (f_) {
      std::fwrite(p, 1, n, f_);
    } else {
      const auto* b = static_cast<const std::uint8_t*>(p);
      buf_.insert(buf_.end(), b, b + n);
    }
  }
  void u32(std::uint32_t v) { put(&v, 4); }
  void head(std::uint32_t t, std::uint32_t n) {
    u32(t);
    u32(n);
  }
  std::FILE* f_ = nullptr;
  bool in_memory_ = false;
  std::vector<std::uint8_t> buf_;
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint64_t>, std::uint32_t> shaders_;
  std::set<std::tuple<std::uint32_t, std::uint32_t, std::uint64_t>> blocks_;
  std::uint64_t mem_bytes_ = 0;
  std::uint32_t draws_ = 0;
};

}  // namespace wcap
