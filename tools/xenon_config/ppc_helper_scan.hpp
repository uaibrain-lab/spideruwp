// SPDX-License-Identifier: MIT
// Locates the Xbox 360 compiler register save/restore helpers that
// XenonRecomp requires in its TOML (`*_14_address`, `*_64_address`).
// Upstream README: "These functions could likely be auto-detected, but there
// is currently no mechanism for it." This header is that mechanism.
//
// Pure, host-only and game-agnostic: it scans big-endian PowerPC code bytes
// that the caller already loaded (e.g. through XenonUtils). It contains no
// game code and no key material. Each helper is matched by its full
// instruction sequence, not only by the first word, and the caller must
// treat zero or multiple matches as a hard failure.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace wos_xenon {

struct CodeRegion {
  std::uint32_t base = 0;            // guest virtual address of data[0]
  const std::uint8_t* data = nullptr;
  std::size_t size = 0;
};

enum class Helper : std::size_t {
  restgprlr_14, savegprlr_14, restfpr_14, savefpr_14,
  restvmx_14, savevmx_14, restvmx_64, savevmx_64, count
};

inline const char* helper_toml_key(Helper h) {
  static const char* const names[] = {
      "restgprlr_14_address", "savegprlr_14_address", "restfpr_14_address",
      "savefpr_14_address",   "restvmx_14_address",   "savevmx_14_address",
      "restvmx_64_address",   "savevmx_64_address"};
  return names[static_cast<std::size_t>(h)];
}

constexpr std::size_t kHelperCount = static_cast<std::size_t>(Helper::count);

namespace detail {

inline std::uint32_t be32(const std::uint8_t* p) {
  return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
         (std::uint32_t(p[2]) << 8) | std::uint32_t(p[3]);
}

inline std::uint32_t d_form(std::uint32_t opcode, std::uint32_t rt,
                            std::uint32_t ra, std::int32_t disp) {
  return (opcode << 26) | (rt << 21) | (ra << 16) |
         (static_cast<std::uint32_t>(disp) & 0xFFFFu);
}

constexpr std::uint32_t kBlr = 0x4E800020u;
constexpr std::uint32_t kR1 = 1, kR11 = 11, kR12 = 12;

// GPR: {std|ld} rN, -0x98 + 8*(N-14)(r1) for N = 14..31, then LR handling.
inline bool match_gpr(const std::uint8_t* p, std::size_t avail, bool save) {
  constexpr std::size_t n = 18;
  // save: 18 std + stw + blr; restore: 18 ld + lwz + mtlr + blr.
  if (avail < (n + (save ? 2 : 3)) * 4) return false;
  const std::uint32_t opcode = save ? 62u : 58u;  // std / ld (DS-form, XO=0)
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::int32_t disp = -0x98 + 8 * static_cast<std::int32_t>(i);
    if (be32(p + 4 * i) != d_form(opcode, 14 + i, kR1, disp)) return false;
  }
  const std::uint8_t* tail = p + 4 * n;
  if (save) {
    // stw r12, -0x8(r1) ; blr   (LR already moved to r12 by the caller)
    return be32(tail) == d_form(36, kR12, kR1, -0x8) &&
           be32(tail + 4) == kBlr;
  }
  // lwz r12, -0x8(r1) ; mtlr r12 ; blr
  return be32(tail) == d_form(32, kR12, kR1, -0x8) &&
         be32(tail + 4) == 0x7D8803A6u && be32(tail + 8) == kBlr;
}

// FPR: {stfd|lfd} fN, -0x90 + 8*(N-14)(r12) for N = 14..31, then blr.
inline bool match_fpr(const std::uint8_t* p, std::size_t avail, bool save) {
  constexpr std::size_t n = 18;
  if (avail < (n + 1) * 4) return false;
  const std::uint32_t opcode = save ? 54u : 50u;  // stfd / lfd
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::int32_t disp = -0x90 + 8 * static_cast<std::int32_t>(i);
    if (be32(p + 4 * i) != d_form(opcode, 14 + i, kR12, disp)) return false;
  }
  return be32(p + 4 * n) == kBlr;
}

inline std::uint32_t li_r11(std::int32_t imm) {  // addi r11, 0, imm
  return d_form(14, kR11, 0, imm);
}

// VMX 14..31: pairs of `li r11, -0x120 + 0x10*k` and `{stvx|lvx} vN, r11, r12`.
inline bool match_vmx14(const std::uint8_t* p, std::size_t avail, bool save) {
  constexpr std::size_t n = 18;
  if (avail < (2 * n + 1) * 4) return false;
  const std::uint32_t xo = save ? 231u : 103u;  // stvx / lvx
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::int32_t imm = -0x120 + 0x10 * static_cast<std::int32_t>(i);
    const std::uint32_t vx = (31u << 26) | ((14 + i) << 21) | (kR11 << 16) |
                             (kR12 << 11) | (xo << 1);
    if (be32(p + 8 * i) != li_r11(imm) || be32(p + 8 * i + 4) != vx)
      return false;
  }
  return be32(p + 8 * n) == kBlr;
}

// VMX128 64..127: pairs of `li r11, -0x400 + 0x10*k` and
// `{stvx128|lvx128} vN, r11, r12`. The VMX128 register field is split across
// the word, so require: primary opcode 4, rA=r11, rB=r12, the exact first
// word documented upstream, a distinct word per pair and the save/load bit.
inline bool match_vmx64(const std::uint8_t* p, std::size_t avail, bool save) {
  constexpr std::size_t n = 64;
  if (avail < (2 * n + 1) * 4) return false;
  const std::uint32_t first = save ? 0x100B61CBu : 0x100B60CBu;
  if (be32(p + 4) != first) return false;
  std::uint32_t previous = 0;
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::int32_t imm = -0x400 + 0x10 * static_cast<std::int32_t>(i);
    if (be32(p + 8 * i) != li_r11(imm)) return false;
    const std::uint32_t w = be32(p + 8 * i + 4);
    if ((w >> 26) != 4u || ((w >> 16) & 31u) != kR11 ||
        ((w >> 11) & 31u) != kR12 || (w & 0x7F3u) != (first & 0x7F3u))
      return false;
    if (i != 0 && w == previous) return false;
    previous = w;
  }
  return be32(p + 8 * n) == kBlr;
}

inline bool match(Helper h, const std::uint8_t* p, std::size_t avail) {
  switch (h) {
    case Helper::restgprlr_14: return match_gpr(p, avail, false);
    case Helper::savegprlr_14: return match_gpr(p, avail, true);
    case Helper::restfpr_14: return match_fpr(p, avail, false);
    case Helper::savefpr_14: return match_fpr(p, avail, true);
    case Helper::restvmx_14: return match_vmx14(p, avail, false);
    case Helper::savevmx_14: return match_vmx14(p, avail, true);
    case Helper::restvmx_64: return match_vmx64(p, avail, false);
    case Helper::savevmx_64: return match_vmx64(p, avail, true);
    case Helper::count: break;
  }
  return false;
}

}  // namespace detail

struct HelperScan {
  std::array<std::vector<std::uint32_t>, kHelperCount> matches{};

  const std::vector<std::uint32_t>& of(Helper h) const {
    return matches[static_cast<std::size_t>(h)];
  }
  // True only when every helper was found exactly once.
  bool unique() const {
    for (const auto& m : matches)
      if (m.size() != 1) return false;
    return true;
  }
};

// Scans every 4-byte aligned guest address of the given code regions.
// Regions with a misaligned base, null data or a 32-bit address overflow are
// skipped and reported through `rejected_regions`.
inline HelperScan scan_ppc_helpers(const std::vector<CodeRegion>& regions,
                                   std::size_t* rejected_regions = nullptr) {
  HelperScan out;
  std::size_t rejected = 0;
  for (const auto& r : regions) {
    if (!r.data || (r.base & 3u) ||
        r.size > (std::uint64_t{1} << 32) - r.base) {
      ++rejected;
      continue;
    }
    for (std::size_t off = 0; off + 4 <= r.size; off += 4) {
      const std::uint8_t* p = r.data + off;
      const std::size_t avail = r.size - off;
      for (std::size_t h = 0; h < kHelperCount; ++h) {
        if (detail::match(static_cast<Helper>(h), p, avail))
          out.matches[h].push_back(r.base + static_cast<std::uint32_t>(off));
      }
    }
  }
  if (rejected_regions) *rejected_regions = rejected;
  return out;
}

// Diagnostic only: addresses whose first instruction equals the documented
// upstream byte pattern of the helper. Never write these to a TOML; they help
// explain why the strict scan found zero or several matches.
inline std::uint32_t helper_first_word(Helper h) {
  static const std::uint32_t words[] = {0xE9C1FF68u, 0xF9C1FF68u, 0xC9CCFF70u,
                                        0xD9CCFF70u, 0x3960FEE0u, 0x3960FEE0u,
                                        0x3960FC00u, 0x3960FC00u};
  return words[static_cast<std::size_t>(h)];
}

inline HelperScan scan_first_word_candidates(
    const std::vector<CodeRegion>& regions) {
  HelperScan out;
  for (const auto& r : regions) {
    if (!r.data || (r.base & 3u) ||
        r.size > (std::uint64_t{1} << 32) - r.base)
      continue;
    for (std::size_t off = 0; off + 4 <= r.size; off += 4) {
      const std::uint32_t w = detail::be32(r.data + off);
      for (std::size_t h = 0; h < kHelperCount; ++h)
        if (w == helper_first_word(static_cast<Helper>(h)))
          out.matches[h].push_back(r.base + static_cast<std::uint32_t>(off));
    }
  }
  return out;
}

}  // namespace wos_xenon
