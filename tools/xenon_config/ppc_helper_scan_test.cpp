// SPDX-License-Identifier: MIT
// Synthetic regression for ppc_helper_scan.hpp. The instruction streams are
// generated from the PowerPC encodings, never copied from a game binary.
#include "ppc_helper_scan.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace wos_xenon;

static void check(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAILED: %s\n", what);
    std::exit(1);
  }
}

namespace {

struct Builder {
  std::vector<std::uint8_t> bytes;
  std::uint32_t base;
  explicit Builder(std::uint32_t b) : base(b) {}
  std::uint32_t here() const {
    return base + static_cast<std::uint32_t>(bytes.size());
  }
  void word(std::uint32_t w) {
    bytes.push_back(std::uint8_t(w >> 24));
    bytes.push_back(std::uint8_t(w >> 16));
    bytes.push_back(std::uint8_t(w >> 8));
    bytes.push_back(std::uint8_t(w));
  }
  void noise(int n) {
    for (int i = 0; i < n; ++i) word(0x60000000u);  // nop
  }
  std::uint32_t gpr(bool save) {
    const auto at = here();
    for (std::uint32_t i = 0; i < 18; ++i)
      word(detail::d_form(save ? 62 : 58, 14 + i, 1, -0x98 + 8 * int(i)));
    if (save) {
      word(detail::d_form(36, 12, 1, -8));
    } else {
      word(detail::d_form(32, 12, 1, -8));
      word(0x7D8803A6u);
    }
    word(detail::kBlr);
    return at;
  }
  std::uint32_t fpr(bool save) {
    const auto at = here();
    for (std::uint32_t i = 0; i < 18; ++i)
      word(detail::d_form(save ? 54 : 50, 14 + i, 12, -0x90 + 8 * int(i)));
    word(detail::kBlr);
    return at;
  }
  std::uint32_t vmx14(bool save) {
    const auto at = here();
    for (std::uint32_t i = 0; i < 18; ++i) {
      word(detail::li_r11(-0x120 + 0x10 * int(i)));
      word((31u << 26) | ((14 + i) << 21) | (11u << 16) | (12u << 11) |
           ((save ? 231u : 103u) << 1));
    }
    word(detail::kBlr);
    return at;
  }
  std::uint32_t vmx64(bool save) {
    const auto at = here();
    const std::uint32_t op = save ? 0x100B61CBu : 0x100B60CBu;
    for (std::uint32_t i = 0; i < 64; ++i) {
      word(detail::li_r11(-0x400 + 0x10 * int(i)));
      const std::uint32_t reg = 64 + i;
      // VMX128 VD128: low 5 bits in 21..25, high 2 bits in bits 2..3.
      word((op & ~((31u << 21) | 0xCu)) | ((reg & 31u) << 21) |
           (((reg >> 5) & 3u) << 2));
    }
    word(detail::kBlr);
    return at;
  }
};

CodeRegion region(const Builder& b) {
  return CodeRegion{b.base, b.bytes.data(), b.bytes.size()};
}

}  // namespace

int main() {
  check(detail::d_form(62, 14, 1, -0x98) == 0xF9C1FF68u, "std encoding");
  check(detail::d_form(58, 14, 1, -0x98) == 0xE9C1FF68u, "ld encoding");
  check(detail::d_form(54, 14, 12, -0x90) == 0xD9CCFF70u, "stfd encoding");
  check(detail::d_form(50, 14, 12, -0x90) == 0xC9CCFF70u, "lfd encoding");
  check(detail::li_r11(-0x120) == 0x3960FEE0u, "li encoding");

  Builder b(0x82000000u);
  b.noise(7);
  std::uint32_t want[kHelperCount] = {};
  want[std::size_t(Helper::restgprlr_14)] = b.gpr(false);
  b.noise(3);
  want[std::size_t(Helper::savegprlr_14)] = b.gpr(true);
  want[std::size_t(Helper::restfpr_14)] = b.fpr(false);
  b.noise(1);
  want[std::size_t(Helper::savefpr_14)] = b.fpr(true);
  want[std::size_t(Helper::restvmx_14)] = b.vmx14(false);
  want[std::size_t(Helper::savevmx_14)] = b.vmx14(true);
  b.noise(2);
  want[std::size_t(Helper::restvmx_64)] = b.vmx64(false);
  want[std::size_t(Helper::savevmx_64)] = b.vmx64(true);
  b.noise(5);

  std::size_t rejected = 99;
  const auto scan = scan_ppc_helpers({region(b)}, &rejected);
  check(rejected == 0, "no rejected regions");
  check(scan.unique(), "all helpers unique");
  for (std::size_t h = 0; h < kHelperCount; ++h)
    check(scan.matches[h].size() == 1 && scan.matches[h][0] == want[h],
          helper_toml_key(static_cast<Helper>(h)));

  // A single corrupted word in the middle of a sequence must break the match.
  {
    Builder c = b;
    const std::size_t off =
        (want[std::size_t(Helper::savefpr_14)] - c.base) + 4 * 9;
    c.bytes[off + 3] ^= 0x08;
    const auto s = scan_ppc_helpers({region(c)});
    check(s.of(Helper::savefpr_14).empty(), "corrupted savefpr rejected");
    check(!s.unique(), "corruption detected as non-unique");
    const auto loose = scan_first_word_candidates({region(c)});
    check(loose.of(Helper::savefpr_14).size() == 1, "loose candidate kept");
  }

  // A truncated region (missing blr) must not match.
  {
    Builder c(0x82100000u);
    c.fpr(true);
    c.bytes.resize(c.bytes.size() - 4);
    check(scan_ppc_helpers({region(c)}).of(Helper::savefpr_14).empty(),
          "truncated sequence rejected");
  }

  // Duplicates are reported, never collapsed.
  {
    Builder c(0x82200000u);
    c.gpr(true);
    c.noise(4);
    c.gpr(true);
    const auto s = scan_ppc_helpers({region(c)});
    check(s.of(Helper::savegprlr_14).size() == 2, "duplicate reported");
    check(!s.unique(), "duplicate not unique");
  }

  // Misaligned or overflowing regions are rejected, not scanned.
  {
    Builder c(0x82300002u);
    c.gpr(true);
    std::size_t rej = 0;
    const auto s = scan_ppc_helpers(
        {region(c), CodeRegion{0xFFFFFFF0u, c.bytes.data(), c.bytes.size()},
         CodeRegion{0x82400000u, nullptr, 16}},
        &rej);
    check(rej == 3, "three bad regions rejected");
    check(s.of(Helper::savegprlr_14).empty(), "bad regions not scanned");
  }

  // Load variant must not be confused with the store variant and vice versa.
  {
    Builder c(0x82500000u);
    c.vmx64(true);
    const auto s = scan_ppc_helpers({region(c)});
    check(s.of(Helper::savevmx_64).size() == 1, "savevmx_64 found");
    check(s.of(Helper::restvmx_64).empty(), "restvmx_64 not confused");
  }

  std::puts("PPC_HELPER_SCAN_OK");
  return 0;
}
