// SPDX-License-Identifier: MIT
// Xenos (Xbox 360 GPU) texture fetch constants, tiled addressing and the
// common texel formats, decoded to RGBA8 on the host. Written from the public
// descriptions of the Xenos texture layout used by open-source emulators; no
// Microsoft or game code. Game-agnostic and host only: memory is read through
// a callback so the decoder can be unit tested on plain buffers.
//
// Also a minimal PNG writer (stored deflate, no compression library needed)
// so frames and textures can be inspected as images.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace xenos {

// Texture formats (fetch constant dword 1, bits 0-5) the decoder handles.
enum Format : std::uint32_t {
  k8 = 2, k1_5_5_5 = 3, k5_6_5 = 4, k8_8_8_8 = 6, k8_8 = 10, k4_4_4_4 = 15,
  kDxt1 = 18, kDxt2_3 = 19, kDxt4_5 = 20,
};

struct TextureInfo {
  std::uint32_t base = 0;    // GPU (physical) address of mip 0
  std::uint32_t format = 0;
  std::uint32_t endian = 0;  // 0 none, 1 8in16, 2 8in32, 3 16in32
  std::uint32_t width = 0, height = 0;  // texels
  std::uint32_t pitch = 0;   // texels per row in memory (multiple of 32)
  std::uint32_t swizzle = 0; // what a shader reads as x, y, z and w: 3 bits each, 0-3 a component, 4 zero, 5 one
  bool tiled = false;
  bool valid = false;
};

inline const char* format_name(std::uint32_t f) {
  switch (f) {
    case k8: return "8";
    case k1_5_5_5: return "1555";
    case k5_6_5: return "565";
    case k8_8_8_8: return "8888";
    case k8_8: return "88";
    case k4_4_4_4: return "4444";
    case kDxt1: return "DXT1";
    case kDxt2_3: return "DXT3";
    case kDxt4_5: return "DXT5";
    default: return nullptr;
  }
}

inline bool is_block_compressed(std::uint32_t f) { return f == kDxt1 || f == kDxt2_3 || f == kDxt4_5; }

// Bytes per element: a texel, or a 4x4 block for DXT formats.
inline std::uint32_t element_bytes(std::uint32_t f) {
  switch (f) {
    case k8: return 1;
    case k1_5_5_5: case k5_6_5: case k8_8: case k4_4_4_4: return 2;
    case k8_8_8_8: return 4;
    case kDxt1: return 8;
    case kDxt2_3: case kDxt4_5: return 16;
    default: return 0;
  }
}

inline std::uint32_t log2_of(std::uint32_t v) {
  std::uint32_t r = 0;
  while ((1u << r) < v) ++r;
  return r;
}

// Parses a 2D texture fetch constant (6 dwords, already in host order).
inline TextureInfo parse_fetch(const std::uint32_t* d) {
  TextureInfo t;
  if ((d[0] & 3u) != 2u) return t;  // fetch type 2 = texture
  t.pitch = ((d[0] >> 22) & 0x1FFu) << 5;
  t.tiled = (d[0] >> 31) & 1u;
  t.format = d[1] & 0x3Fu;
  t.endian = (d[1] >> 6) & 3u;
  t.swizzle = (d[3] >> 1) & 0xFFFu;
  t.base = d[1] & 0xFFFFF000u;
  t.width = (d[2] & 0x1FFFu) + 1;
  t.height = ((d[2] >> 13) & 0x1FFFu) + 1;
  if (t.pitch == 0) t.pitch = (t.width + 31u) & ~31u;
  t.valid = t.base != 0 && element_bytes(t.format) != 0 && t.width <= 4096 && t.height <= 4096;
  return t;
}

// The same swizzle over the RGBA8 texels decode() makes: formats of packed bits
// have blue in their lowest component, and one of a single component has it in all.
inline std::uint32_t rgba_swizzle(const TextureInfo& t) {
  const bool bgra = t.format == k8_8_8_8 || t.format == k5_6_5 || t.format == k1_5_5_5 || t.format == k4_4_4_4;
  std::uint32_t out = 0;
  for (std::uint32_t i = 0; i < 4; ++i) {
    std::uint32_t c = (t.swizzle >> (3 * i)) & 7u;
    if (bgra && (c == 0 || c == 2)) c ^= 2u;
    if (t.format == k8 && c < 4) c = 0;
    if (c > 5) c = i;
    out |= c << (3 * i);
  }
  return out;
}

// Bytes from one cube face (or array slice) to the next: the face's tiled
// size (rows and pitch in elements rounded up to 32) rounded up to 4 KB.
inline std::uint32_t face_stride(const TextureInfo& t) {
  const bool bc = is_block_compressed(t.format);
  const std::uint32_t bw = bc ? 4u : 1u;
  const std::uint32_t cols = (((t.pitch + bw - 1) / bw) + 31u) & ~31u;
  const std::uint32_t rows = (((t.height + bw - 1) / bw) + 31u) & ~31u;
  return (cols * rows * element_bytes(t.format) + 0xFFFu) & ~0xFFFu;
}

// Byte offset of element (x, y) in a tiled 2D surface whose row pitch is
// `pitch` elements (a multiple of 32) and whose elements are 2^log2_bpp bytes.
inline std::uint32_t tiled_offset(std::uint32_t x, std::uint32_t y, std::uint32_t pitch,
                                  std::uint32_t log2_bpp) {
  const std::uint32_t macro_outer = ((y >> 5) * (pitch >> 5)) << (log2_bpp + 7);
  const std::uint32_t micro_outer = ((y & 6u) << 2) << log2_bpp;
  const std::uint32_t outer = macro_outer + ((micro_outer & ~0xFu) << 1) + (micro_outer & 0xFu) +
                              ((y & 8u) << (3 + log2_bpp)) + ((y & 1u) << 4);
  const std::uint32_t macro = (x >> 5) << (log2_bpp + 7);
  const std::uint32_t micro = (x & 7u) << log2_bpp;
  const std::uint32_t offset = outer + (macro + ((micro & ~0xFu) << 1) + (micro & 0xFu));
  return ((offset & ~0x1FFu) << 3) + ((offset & 0x1C0u) << 2) + (offset & 0x3Fu) +
         ((y & 16u) << 7) + (((((y & 8u) >> 2) + (x >> 3)) & 3u) << 6);
}

// Undoes the endian mode on a run of bytes in place (groups of 4).
inline void unswap(std::uint8_t* p, std::size_t n, std::uint32_t endian) {
  for (std::size_t i = 0; i + 4 <= n; i += 4) {
    std::uint8_t* q = p + i;
    switch (endian) {
      case 1: std::swap(q[0], q[1]); std::swap(q[2], q[3]); break;
      case 2: std::swap(q[0], q[3]); std::swap(q[1], q[2]); break;
      case 3: std::swap(q[0], q[2]); std::swap(q[1], q[3]); break;
      default: break;
    }
  }
}

// Where the smaller mips of a 2D texture are: one run of memory from the mip
// address on, each level with its power-of-two size (pitch and rows in elements
// rounded up to 32) in whole 4 KB pages. Levels of 16 texels and less share one
// tile (the packed tail); they are left out.
struct Mips {
  std::uint32_t base = 0, count = 0;  // levels 1 .. count
  std::uint32_t bytes = 0;            // of all of them
  std::uint32_t offset[14] = {}, pitch[14] = {};  // by level - 1; pitch in texels
};

inline Mips parse_mips(const std::uint32_t* d, const TextureInfo& t) {
  Mips m;
  m.base = d[5] & 0xFFFFF000u;
  const std::uint32_t last = (d[4] >> 6) & 15u;
  if (!t.valid || !m.base || !last || ((d[5] >> 9) & 3u) != 1u) return m;
  const std::uint32_t lw = log2_of(t.width), lh = log2_of(t.height), eb = element_bytes(t.format);
  const std::uint32_t bw = is_block_compressed(t.format) ? 4u : 1u;
  for (std::uint32_t level = 1; level <= last && level < 14; ++level) {
    if (std::min(lw, lh) < level + 5) break;
    const std::uint32_t cols = (((1u << (lw - level)) / bw) + 31u) & ~31u;
    const std::uint32_t rows = (((1u << (lh - level)) / bw) + 31u) & ~31u;
    m.offset[level - 1] = m.bytes;
    m.pitch[level - 1] = cols * bw;
    m.bytes += (cols * rows * eb + 0xFFFu) & ~0xFFFu;
    m.count = level;
  }
  return m;
}

// One level of the texture as a texture of its own.
inline TextureInfo mip_info(const TextureInfo& t, const Mips& m, std::uint32_t level) {
  if (!level) return t;
  TextureInfo s = t;
  s.base = m.base + m.offset[level - 1];
  s.pitch = m.pitch[level - 1];
  s.width = std::max(1u, t.width >> level);
  s.height = std::max(1u, t.height >> level);
  return s;
}

// The 4x4 blocks of a DXT texture in rows, as BC1/BC2/BC3 have them.
// memory: the face_stride(t) bytes at t.base.
inline std::vector<std::uint8_t> linear_blocks(const TextureInfo& t, const std::uint8_t* memory) {
  const std::uint32_t eb = element_bytes(t.format), lb = log2_of(eb);
  const std::uint32_t w = (t.width + 3) / 4, h = (t.height + 3) / 4, pitch = (t.pitch / 4 + 31u) & ~31u;
  std::vector<std::uint8_t> out(std::size_t(w) * h * eb);
  std::uint8_t* to = out.data();
  for (std::uint32_t y = 0; y < h; ++y)
    for (std::uint32_t x = 0; x < w; ++x, to += eb)
      std::memcpy(to, memory + (t.tiled ? tiled_offset(x, y, pitch, lb) : (y * pitch + x) * eb), eb);
  unswap(out.data(), out.size(), t.endian);
  return out;
}

inline std::uint32_t rgba(std::uint32_t r, std::uint32_t g, std::uint32_t b, std::uint32_t a) {
  return (r & 0xFFu) | ((g & 0xFFu) << 8) | ((b & 0xFFu) << 16) | ((a & 0xFFu) << 24);
}

inline std::uint32_t from565(std::uint32_t c) {
  const std::uint32_t r = (c >> 11) & 31u, g = (c >> 5) & 63u, b = c & 31u;
  return rgba((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2), 255);
}

// Colour part of a DXT block (8 bytes, little endian after unswap).
inline void dxt_colors(const std::uint8_t* b, bool dxt1, std::uint32_t out[16]) {
  const std::uint32_t c0 = b[0] | (b[1] << 8), c1 = b[2] | (b[3] << 8);
  std::uint32_t pal[4];
  pal[0] = from565(c0);
  pal[1] = from565(c1);
  auto ch = [](std::uint32_t c, int s) { return (c >> s) & 0xFFu; };
  if (c0 > c1 || !dxt1) {
    pal[2] = rgba((2 * ch(pal[0], 0) + ch(pal[1], 0)) / 3, (2 * ch(pal[0], 8) + ch(pal[1], 8)) / 3,
                  (2 * ch(pal[0], 16) + ch(pal[1], 16)) / 3, 255);
    pal[3] = rgba((ch(pal[0], 0) + 2 * ch(pal[1], 0)) / 3, (ch(pal[0], 8) + 2 * ch(pal[1], 8)) / 3,
                  (ch(pal[0], 16) + 2 * ch(pal[1], 16)) / 3, 255);
  } else {
    pal[2] = rgba((ch(pal[0], 0) + ch(pal[1], 0)) / 2, (ch(pal[0], 8) + ch(pal[1], 8)) / 2,
                  (ch(pal[0], 16) + ch(pal[1], 16)) / 2, 255);
    pal[3] = 0;
  }
  const std::uint32_t bits = b[4] | (b[5] << 8) | (b[6] << 16) | (std::uint32_t(b[7]) << 24);
  for (int i = 0; i < 16; ++i) out[i] = pal[(bits >> (2 * i)) & 3u];
}

inline void dxt5_alpha(const std::uint8_t* b, std::uint32_t out[16]) {
  std::uint32_t a[8];
  a[0] = b[0];
  a[1] = b[1];
  if (a[0] > a[1]) {
    for (int i = 1; i < 7; ++i) a[1 + i] = ((7 - i) * a[0] + i * a[1]) / 7;
  } else {
    for (int i = 1; i < 5; ++i) a[1 + i] = ((5 - i) * a[0] + i * a[1]) / 5;
    a[6] = 0;
    a[7] = 255;
  }
  std::uint64_t bits = 0;
  for (int i = 0; i < 6; ++i) bits |= std::uint64_t(b[2 + i]) << (8 * i);
  for (int i = 0; i < 16; ++i)
    out[i] = (out[i] & 0x00FFFFFFu) | (a[(bits >> (3 * i)) & 7u] << 24);
}

// Decodes mip 0 of a texture to RGBA8 (row-major, width x height).
// read(addr, dst, n) copies n bytes of GPU memory at GPU address addr.
inline std::vector<std::uint32_t> decode(
    const TextureInfo& t, const std::function<void(std::uint32_t, std::uint8_t*, std::uint32_t)>& read) {
  std::vector<std::uint32_t> img;
  if (!t.valid) return img;
  img.assign(std::size_t(t.width) * t.height, 0);
  const bool bc = is_block_compressed(t.format);
  const std::uint32_t eb = element_bytes(t.format), lb = log2_of(eb);
  const std::uint32_t ew = bc ? (t.width + 3) / 4 : t.width, eh = bc ? (t.height + 3) / 4 : t.height;
  const std::uint32_t pitch = bc ? ((t.pitch / 4 + 31u) & ~31u) : t.pitch;
  std::uint8_t e[16];
  for (std::uint32_t y = 0; y < eh; ++y) {
    for (std::uint32_t x = 0; x < ew; ++x) {
      const std::uint32_t off = t.tiled ? tiled_offset(x, y, pitch, lb) : (y * pitch + x) * eb;
      // Endian swaps work on 4-byte groups, so read the aligned group.
      std::uint8_t g[16];
      const std::uint32_t start = off & ~3u, len = eb < 4 ? 4 : eb;
      read(t.base + start, g, len);
      unswap(g, len, t.endian);
      for (std::uint32_t i = 0; i < eb; ++i) e[i] = g[(off - start) + i];
      if (bc) {
        std::uint32_t px[16];
        if (t.format == kDxt1) {
          dxt_colors(e, true, px);
        } else if (t.format == kDxt2_3) {
          dxt_colors(e + 8, false, px);
          for (int i = 0; i < 16; ++i)
            px[i] = (px[i] & 0x00FFFFFFu) | ((((e[i / 2] >> (4 * (i & 1))) & 15u) * 17u) << 24);
        } else {
          dxt_colors(e + 8, false, px);
          dxt5_alpha(e, px);
        }
        for (std::uint32_t py = 0; py < 4; ++py)
          for (std::uint32_t qx = 0; qx < 4; ++qx) {
            const std::uint32_t X = x * 4 + qx, Y = y * 4 + py;
            if (X < t.width && Y < t.height) img[std::size_t(Y) * t.width + X] = px[py * 4 + qx];
          }
        continue;
      }
      std::uint32_t c = 0;
      const std::uint32_t v16 = e[0] | (eb > 1 ? (e[1] << 8) : 0);
      switch (t.format) {
        case k8: c = rgba(e[0], e[0], e[0], 255); break;
        case k8_8: c = rgba(e[0], e[1], 0, 255); break;
        case k5_6_5: c = from565(v16); break;
        case k1_5_5_5: {
          const std::uint32_t r = (v16 >> 10) & 31u, g = (v16 >> 5) & 31u, b = v16 & 31u;
          c = rgba(r << 3 | r >> 2, g << 3 | g >> 2, b << 3 | b >> 2, (v16 >> 15) ? 255 : 0);
          break;
        }
        case k4_4_4_4:
          c = rgba(((v16 >> 8) & 15u) * 17u, ((v16 >> 4) & 15u) * 17u, (v16 & 15u) * 17u,
                   ((v16 >> 12) & 15u) * 17u);
          break;
        case k8_8_8_8: c = rgba(e[2], e[1], e[0], e[3]); break;  // BGRA in memory
        default: break;
      }
      img[std::size_t(y) * t.width + x] = c;
    }
  }
  return img;
}

// ---- PNG writer (RGBA8, stored deflate) ----------------------------------

inline std::uint32_t crc32(const std::uint8_t* p, std::size_t n, std::uint32_t c = 0) {
  c = ~c;
  for (std::size_t i = 0; i < n; ++i) {
    c ^= p[i];
    for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return ~c;
}

inline std::vector<std::uint8_t> encode_png(const std::vector<std::uint32_t>& px, std::uint32_t w,
                                            std::uint32_t h) {
  std::vector<std::uint8_t> raw;
  raw.reserve(std::size_t(h) * (w * 4 + 1));
  for (std::uint32_t y = 0; y < h; ++y) {
    raw.push_back(0);  // filter: none
    for (std::uint32_t x = 0; x < w; ++x) {
      const std::uint32_t c = px[std::size_t(y) * w + x];
      for (int k = 0; k < 4; ++k) raw.push_back(std::uint8_t(c >> (8 * k)));
    }
  }
  std::vector<std::uint8_t> z = {0x78, 0x01};
  std::uint32_t a = 1, b = 0;
  for (std::uint8_t v : raw) {
    a = (a + v) % 65521u;
    b = (b + a) % 65521u;
  }
  for (std::size_t i = 0; i < raw.size() || i == 0; i += 65535) {
    const std::size_t n = std::min<std::size_t>(65535, raw.size() - i);
    z.push_back(i + n >= raw.size() ? 1 : 0);
    z.push_back(std::uint8_t(n));
    z.push_back(std::uint8_t(n >> 8));
    z.push_back(std::uint8_t(~n));
    z.push_back(std::uint8_t(~n >> 8));
    z.insert(z.end(), raw.begin() + std::ptrdiff_t(i), raw.begin() + std::ptrdiff_t(i + n));
    if (raw.empty()) break;
  }
  const std::uint32_t adler = (b << 16) | a;
  for (int k = 3; k >= 0; --k) z.push_back(std::uint8_t(adler >> (8 * k)));

  std::vector<std::uint8_t> out = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  auto chunk = [&](const char* type, const std::vector<std::uint8_t>& data) {
    const std::uint32_t n = std::uint32_t(data.size());
    for (int k = 3; k >= 0; --k) out.push_back(std::uint8_t(n >> (8 * k)));
    std::vector<std::uint8_t> td(type, type + 4);
    td.insert(td.end(), data.begin(), data.end());
    out.insert(out.end(), td.begin(), td.end());
    const std::uint32_t c = crc32(td.data(), td.size());
    for (int k = 3; k >= 0; --k) out.push_back(std::uint8_t(c >> (8 * k)));
  };
  std::vector<std::uint8_t> ihdr;
  for (std::uint32_t v : {w, h})
    for (int k = 3; k >= 0; --k) ihdr.push_back(std::uint8_t(v >> (8 * k)));
  ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});  // 8-bit RGBA, no interlace
  chunk("IHDR", ihdr);
  chunk("IDAT", z);
  chunk("IEND", {});
  return out;
}

inline bool write_png(const std::string& path, const std::vector<std::uint32_t>& px, std::uint32_t w,
                      std::uint32_t h) {
  const auto bytes = encode_png(px, w, h);
  std::FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
  std::fclose(f);
  return ok;
}

}  // namespace xenos
