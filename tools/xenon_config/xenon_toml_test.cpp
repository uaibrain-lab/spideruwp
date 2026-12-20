// SPDX-License-Identifier: MIT
#include "xenon_toml.hpp"

#include <cstdio>
#include <cstdlib>

using namespace wos_xenon;

static void check(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAILED: %s\n", what);
    std::exit(1);
  }
}

static HelperScan full_scan() {
  HelperScan s;
  for (std::size_t h = 0; h < kHelperCount; ++h)
    s.matches[h].push_back(0x82000000u + 0x100u * static_cast<std::uint32_t>(h));
  return s;
}

static bool contains(const std::string& hay, const char* needle) {
  return hay.find(needle) != std::string::npos;
}

int main() {
  RecompPaths p;
  p.file_path = "private/default.xex";
  p.out_directory_path = "ppc";
  p.switch_table_file_path = "wos_switch_tables.toml";

  std::string err;
  auto t = emit_recomp_toml(p, full_scan(), &err);
  check(t.has_value(), "basic emit");
  check(contains(*t, "[main]\n"), "main table");
  check(contains(*t, "file_path = \"private/default.xex\"\n"), "file path");
  check(!contains(*t, "patch_file_path"), "no patch key without XEXP");
  check(contains(*t, "restgprlr_14_address = 0x82000000\n"), "first helper");
  check(contains(*t, "savevmx_64_address = 0x82000700\n"), "last helper");
  check(contains(*t, "non_volatile_as_local = false\n"), "optimizations off");

  // Patch requires patched output and vice versa.
  {
    RecompPaths q = p;
    q.patch_file_path = "private/default.xexp";
    check(!emit_recomp_toml(q, full_scan(), &err), "patch without patched");
    q.patched_file_path = "private/default_patched.xex";
    auto u = emit_recomp_toml(q, full_scan(), &err);
    check(u && contains(*u, "patched_file_path = \"private/default_patched.xex\""),
          "patched path emitted");
    RecompPaths r = p;
    r.patched_file_path = "x.xex";
    check(!emit_recomp_toml(r, full_scan(), &err), "patched without patch");
  }

  // Quotes and backslashes are escaped; control characters are refused.
  {
    RecompPaths q = p;
    q.file_path = "C:\\jogos\\\"wos\"\\default.xex";
    auto u = emit_recomp_toml(q, full_scan(), &err);
    check(u && contains(*u, "file_path = \"C:\\\\jogos\\\\\\\"wos\\\"\\\\default.xex\""),
          "escaped path");
    q.file_path = "a\nb = 1";
    check(!emit_recomp_toml(q, full_scan(), &err), "newline injection refused");
  }

  // Missing or ambiguous helpers fail closed with a reason.
  {
    HelperScan s = full_scan();
    s.matches[static_cast<std::size_t>(Helper::savefpr_14)].clear();
    check(!emit_recomp_toml(p, s, &err) && contains(err, "savefpr_14_address: not found"),
          "missing helper");
    s = full_scan();
    s.matches[static_cast<std::size_t>(Helper::restvmx_64)].push_back(0x83000000u);
    check(!emit_recomp_toml(p, s, &err) && contains(err, "ambiguous (2 matches)"),
          "ambiguous helper");
  }

  // Required paths.
  {
    RecompPaths q = p;
    q.out_directory_path.clear();
    check(!emit_recomp_toml(q, full_scan(), &err), "out dir required");
  }

  std::puts("XENON_TOML_OK");
  return 0;
}
