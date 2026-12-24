// SPDX-License-Identifier: MIT
// Takes the compressed textures out of the user's own game files (packs/*.XEPACK),
// named by what they hold as WOS_TEXTURE_DUMP names them, for scripts/texture_pack.py.
//
//   extract_textures <packs folder> <out folder>
//
// Writes <hash>.dds and names.txt (hash, format, width, height, the game's name).
// What comes out is game data: private, never in Git.
//
// A pack is a row of 512 KB blocks: "NCH\0", compressed size, hash, size, offset,
// hash, end, 1, then LZO1X data. Inside lie archives, "APKF": seven words (the
// sixth is the header's size), then for each type of resource a tag, version,
// parts (1 or 2), directory offset, count, alignment and the second part's memory.
// A directory entry is name, hash and the size of each part. After the names come
// the sections: "IMG" has the first parts (a texture's: its 0x84 byte header), "PHYS"
// the second ones, textures first, each on a 4 KB page.
#include "../boot_probe/xenos_texture.h"
#include "wos_texture_pack.h"

#include <cstdio>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

using Bytes = std::vector<std::uint8_t>;

static std::uint32_t be(const Bytes& d, std::size_t o) {
  return o + 4 <= d.size() ? std::uint32_t(d[o]) << 24 | d[o + 1] << 16 | d[o + 2] << 8 | d[o + 3] : 0;
}

static bool lzo1x(const std::uint8_t* p, const std::uint8_t* end, Bytes& out) {
  int state = 0;
  auto literals = [&](std::size_t n) {
    if (std::size_t(end - p) < n) return false;
    out.insert(out.end(), p, p + n);
    p += n;
    return true;
  };
  auto longer = [&](std::size_t base) {
    std::size_t v = base;
    while (p < end && !*p) v += 255, ++p;
    return p < end ? v + *p++ : v;
  };
  if (p < end && *p > 17) {
    const std::size_t n = *p++ - 17u;
    if (!literals(n)) return false;
    state = n < 4 ? int(n) : 4;
  }
  while (end - p >= 2) {
    const std::size_t t = *p++;
    std::size_t back, n, more;
    if (t < 16) {
      if (state == 0) {
        if (!literals(t ? t + 3 : longer(15) + 3)) return false;
        state = 4;
        continue;
      }
      back = (state < 4 ? 1 : 2049) + (t >> 2) + (std::size_t(*p++) << 2);
      n = state < 4 ? 2 : 3;
      more = t & 3;
    } else if (t >= 64) {
      back = 1 + ((t >> 2) & 7) + (std::size_t(*p++) << 3);
      n = (t >> 5) + 1;
      more = t & 3;
    } else {
      const std::size_t mask = t >= 32 ? 31 : 7;
      n = (t & mask ? t & mask : longer(mask)) + 2;
      if (end - p < 2) return false;
      const std::size_t low = (p[0] >> 2) + (std::size_t(p[1]) << 6);
      more = p[0] & 3;
      p += 2;
      if (t >= 32) back = 1 + low;
      else {
        back = ((t & 8) << 11) + low;
        if (!back) return p == end;
        back += 16384;
      }
    }
    if (back > out.size()) return false;
    for (std::size_t i = 0; i < n; ++i) out.push_back(out[out.size() - back]);
    if (more && !literals(more)) return false;
    state = int(more);
  }
  return false;
}

static Bytes read(const std::filesystem::path& p) {
  Bytes d(std::size_t(std::filesystem::file_size(p)));
  std::FILE* f = _wfopen(p.c_str(), L"rb");
  if (!f || std::fread(d.data(), 1, d.size(), f) != d.size()) d.clear();
  if (f) std::fclose(f);
  return d;
}

int main(int argc, char** argv) {
  if (argc != 3) return std::fprintf(stderr, "usage: %s <packs folder> <out folder>\n", argv[0]), 2;
  std::filesystem::create_directories(argv[2]);
  std::FILE* names = std::fopen((std::string(argv[2]) + "/names.txt").c_str(), "wb");
  if (!names) return 1;
  std::set<std::uint64_t> seen;
  unsigned packs = 0, bad = 0, all = 0;
  for (const auto& e : std::filesystem::directory_iterator(argv[1])) {
    if (e.path().extension() != ".XEPACK") continue;
    const Bytes file = read(e.path());
    Bytes d;
    bool ok = !file.empty();
    for (std::size_t at = 0; ok && at + 32 <= file.size() && be(file, at) == 0x4E434800u; at += 0x80000) {
      const std::size_t n = be(file, at + 4);
      ok = at + 32 + n <= file.size() && be(file, at + 16) == d.size() && lzo1x(&file[at + 32], &file[at + 32] + n, d);
    }
    ++packs;
    if (!ok) {
      ++bad;
      std::fprintf(stderr, "cannot unpack %s\n", e.path().string().c_str());
      continue;
    }
    for (std::size_t x = 0; x + 64 < d.size(); x += 4) {
      if (be(d, x) != 0x41504B46u) continue;
      struct Item { std::size_t head, body; std::uint32_t bytes; std::string name; };
      std::vector<Item> items;
      std::size_t body = 0;
      for (std::size_t t = x + 28;; t += 28) {
        const std::uint32_t tag = be(d, t), parts = be(d, t + 8), count = be(d, t + 16);
        if (!tag || parts < 1 || parts > 2 || count > 200000) break;
        if (tag != 0x584554u || parts != 2) continue;
        for (std::uint32_t i = 0; i < count; ++i) {
          const std::size_t w = t + 12 + be(d, t + 12) + i * 16;
          Item it{0, body, be(d, w + 12), ""};
          for (std::size_t c = w + be(d, w); c < d.size() && d[c] >= 32 && d[c] < 127; ++c) it.name += char(d[c]);
          items.push_back(it);
          body = (body + it.bytes + 4095) / 4096 * 4096;
        }
      }
      if (items.empty()) continue;
      // The two sections: tag, 0, alignment, 0, size, offset from its own place.
      const std::size_t img = x + 20 + be(d, x + 20), phys = img + 24;
      if (be(d, img) != 0x474D49u || be(d, phys) != 0x53594850u) {
        ++bad;
        std::fprintf(stderr, "%s: no sections at %zx\n", e.path().string().c_str(), x);
        continue;
      }
      // The headers, one after another: the first is told by its unchanging words.
      static constexpr std::uint32_t kHead[] = {1, 0, 0, 0, 0xFFFF0000u, 0xFFFF0000u};
      const std::size_t base = phys + 20 + be(d, phys + 20);
      std::size_t head = img + 20 + be(d, img + 20);
      for (;; head += 4) {
        bool all_same = head + 0x84 <= base;
        for (int i = 0; i < 6 && all_same; ++i) all_same = be(d, head + 88 + 4 * i) == kHead[i];
        if (all_same || head + 0x84 > base) break;
      }
      for (Item& it : items) it.head = head, head += 0x84;
      for (const Item& it : items) {
        std::uint32_t fetch[6];
        for (int i = 0; i < 6; ++i) fetch[i] = be(d, it.head + 112 + 4 * i);
        fetch[1] |= 0x1000u;  // an address: the game fills it in
        const xenos::TextureInfo t = xenos::parse_fetch(fetch);
        if (!t.valid) {
          ++bad;
          std::fprintf(stderr, "%s: %s is not a texture\n", e.path().string().c_str(), it.name.c_str());
          continue;
        }
        if (!xenos::is_block_compressed(t.format) || (t.width & 3u) || (t.height & 3u)) continue;
        const std::size_t at = base + it.body, n = xenos::face_stride(t);
        if (n > it.bytes || at + n > d.size()) {
          ++bad;
          continue;
        }
        const Bytes blocks = xenos::linear_blocks(t, &d[at]);
        const std::uint64_t name = wos_render::texture_name(t.format, t.width, t.height, blocks.data(), blocks.size());
        ++all;
        if (!seen.insert(name).second) continue;
        std::fprintf(names, "%016llx %s %u %u %s %s\n", (unsigned long long)name, xenos::format_name(t.format), t.width, t.height,
                     it.name.c_str(), e.path().stem().string().c_str());
        wos_render::write_dds(std::string(argv[2]), name, t.format, t.width, t.height, blocks);
      }
    }
  }
  std::fclose(names);
  std::fprintf(stderr, "%u packs, %u textures, %zu different, %u bad\n", packs, all, seen.size(), bad);
  return bad ? 1 : 0;
}
