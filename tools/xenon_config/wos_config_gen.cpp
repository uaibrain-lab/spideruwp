// SPDX-License-Identifier: MIT
// wos_config_gen: build the XenonRecomp TOML for the operator's own private
// Web of Shadows copy. Loads the XEX (and applies an optional XEXP title
// update) with the pinned upstream XenonUtils, scans the code sections for the
// register save/restore helpers and writes the [main] TOML next to the game.
//
// Usage:
//   wos_config_gen --xex <default.xex> [--xexp <default.xexp>
//                  --patched <default_patched.xex>] --ppc-out <dir>
//                  --switch-tables <wos_switch_tables.toml> --out <wos.toml>
//
// Everything it reads or writes is private and must stay outside Git; the
// pipeline (scripts/recompile_pipeline.py) refuses paths inside the repo.
#include "ppc_helper_scan.hpp"
#include "xenon_toml.hpp"

#include <file.h>
#include <image.h>
#include <xex_patcher.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace wos_xenon;

namespace {

int usage() {
  std::fprintf(stderr,
               "usage: wos_config_gen --xex X [--xexp P --patched Q] "
               "--ppc-out DIR --switch-tables T --out wos.toml\n");
  return 2;
}

std::string rel(const fs::path& target, const fs::path& toml_dir) {
  return fs::relative(fs::absolute(target), toml_dir).generic_string();
}

const char* patch_result(XexPatcher::Result r) {
  switch (r) {
    case XexPatcher::Result::Success: return "ok";
    case XexPatcher::Result::FileOpenFailed: return "file open failed";
    case XexPatcher::Result::FileWriteFailed: return "file write failed";
    case XexPatcher::Result::XexFileUnsupported: return "XEX unsupported";
    case XexPatcher::Result::XexFileInvalid: return "XEX invalid";
    case XexPatcher::Result::PatchFileInvalid: return "XEXP invalid";
    case XexPatcher::Result::PatchIncompatible: return "XEXP incompatible";
    case XexPatcher::Result::PatchFailed: return "patch failed";
    case XexPatcher::Result::PatchUnsupported: return "patch unsupported";
  }
  return "unknown";
}

void print_list(const char* key, const std::vector<std::uint32_t>& v) {
  std::printf("    \"%s\": [", key);
  for (std::size_t i = 0; i < v.size() && i < 16; ++i)
    std::printf("%s\"%s\"", i ? ", " : "", hex32(v[i]).c_str());
  if (v.size() > 16) std::printf(", \"...+%zu\"", v.size() - 16);
  std::printf("]");
}

}  // namespace

int main(int argc, char** argv) {
  std::map<std::string, std::string> a;
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::string k = argv[i];
    if (k.rfind("--", 0) != 0) return usage();
    a[k.substr(2)] = argv[i + 1];
  }
  if (argc % 2 == 0 || !a.count("xex") || !a.count("ppc-out") ||
      !a.count("switch-tables") || !a.count("out"))
    return usage();
  if (a.count("xexp") != a.count("patched")) {
    std::fprintf(stderr, "ERROR: --xexp and --patched go together\n");
    return 2;
  }

  const fs::path out = fs::absolute(a["out"]);
  const fs::path toml_dir = out.parent_path();

  std::vector<std::uint8_t> xex = LoadFile(a["xex"]);
  if (xex.size() < 4) {
    std::fprintf(stderr, "ERROR: cannot read XEX\n");
    return 1;
  }

  std::vector<std::uint8_t> scanned = xex;
  if (a.count("xexp")) {
    const std::vector<std::uint8_t> patch = LoadFile(a["xexp"]);
    if (patch.empty()) {
      std::fprintf(stderr, "ERROR: cannot read XEXP\n");
      return 1;
    }
    std::vector<std::uint8_t> patched;
    const auto r = XexPatcher::apply(xex.data(), xex.size(), patch.data(),
                                     patch.size(), patched, false);
    if (r != XexPatcher::Result::Success) {
      std::fprintf(stderr, "ERROR: XEXP apply: %s\n", patch_result(r));
      return 1;
    }
    // Always rewrite from the current inputs so a stale patched image from
    // another title update can never be scanned or recompiled.
    const fs::path tmp = fs::path(a["patched"]).string() + ".partial";
    {
      std::ofstream s(tmp, std::ios::binary | std::ios::trunc);
      s.write(reinterpret_cast<const char*>(patched.data()),
              static_cast<std::streamsize>(patched.size()));
      if (!s) {
        std::fprintf(stderr, "ERROR: cannot write patched XEX\n");
        return 1;
      }
    }
    fs::rename(tmp, a["patched"]);
    scanned = std::move(patched);
  }

  const Image image = Image::ParseImage(scanned.data(), scanned.size());
  if (!image.data || image.sections.empty()) {
    std::fprintf(stderr, "ERROR: XenonUtils could not load the image\n");
    return 1;
  }

  std::vector<CodeRegion> code;
  const std::uint8_t* lo = image.data.get();
  const std::uint8_t* hi = lo + image.size;
  for (const auto& s : image.sections) {
    if (!(s.flags & SectionFlags_Code)) continue;
    if (s.data < lo || s.data > hi || s.size > std::size_t(hi - s.data)) {
      std::fprintf(stderr, "ERROR: section %s outside the loaded image\n",
                   s.name.c_str());
      return 1;
    }
    code.push_back(CodeRegion{static_cast<std::uint32_t>(s.base), s.data, s.size});
  }

  std::size_t rejected = 0;
  const HelperScan scan = scan_ppc_helpers(code, &rejected);
  const HelperScan loose = scan_first_word_candidates(code);

  std::printf("{\n  \"image_base\": \"%s\",\n  \"entry_point\": \"%s\",\n",
              hex32(static_cast<std::uint32_t>(image.base)).c_str(),
              hex32(static_cast<std::uint32_t>(image.entry_point)).c_str());
  std::printf("  \"code_sections\": %zu,\n  \"rejected_regions\": %zu,\n",
              code.size(), rejected);
  std::printf("  \"helpers\": {\n");
  for (std::size_t h = 0; h < kHelperCount; ++h) {
    print_list(helper_toml_key(static_cast<Helper>(h)), scan.matches[h]);
    std::printf("%s\n", h + 1 < kHelperCount ? "," : "");
  }
  std::printf("  },\n  \"first_word_candidates\": {\n");
  for (std::size_t h = 0; h < kHelperCount; ++h) {
    print_list(helper_toml_key(static_cast<Helper>(h)), loose.matches[h]);
    std::printf("%s\n", h + 1 < kHelperCount ? "," : "");
  }
  std::printf("  }\n}\n");

  RecompPaths p;
  p.file_path = rel(a["xex"], toml_dir);
  if (a.count("xexp")) {
    p.patch_file_path = rel(a["xexp"], toml_dir);
    p.patched_file_path = rel(a["patched"], toml_dir);
  }
  p.out_directory_path = rel(a["ppc-out"], toml_dir);
  p.switch_table_file_path = rel(a["switch-tables"], toml_dir);

  std::string err;
  const auto toml = emit_recomp_toml(p, scan, &err);
  if (!toml) {
    std::fprintf(stderr, "ERROR: %s\n", err.c_str());
    return 1;
  }
  std::ofstream s(out, std::ios::binary | std::ios::trunc);
  s << *toml;
  if (!s) {
    std::fprintf(stderr, "ERROR: cannot write %s\n", out.string().c_str());
    return 1;
  }
  std::fprintf(stderr, "WOS_CONFIG_GEN_OK %s\n", out.string().c_str());
  return 0;
}
