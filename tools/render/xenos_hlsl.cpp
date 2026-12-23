// SPDX-License-Identifier: MIT
// Translates Xenos shaders to HLSL with XenosRecomp's recompiler (patched with
// tools/render/xenosrecomp-wos.patch, built with -DWOS_RECOMP).
//
//   xenos_hlsl container.bin out.hlsl include.hlsli
//       a D3D shader container as the game ships it (header + microcode)
//   xenos_hlsl --ucode vs|ps ucode.bin out.hlsl include.hlsli [interpolators] [ps_position_reg]
//       bare microcode (big-endian dwords, as IM_LOAD reads it). The tool wraps it
//       in a container whose interpolator i is TEXCOORDi in register i, so vertex
//       export i meets pixel input i whatever shader pair the game binds.
#include "shader_recompiler.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

namespace {
std::vector<uint8_t> read_file(const char* p) {
  std::vector<uint8_t> d;
  FILE* f = std::fopen(p, "rb");
  if (!f) return d;
  std::fseek(f, 0, SEEK_END);
  d.resize(size_t(std::ftell(f)));
  std::fseek(f, 0, SEEK_SET);
  if (std::fread(d.data(), 1, d.size(), f) != d.size()) d.clear();
  std::fclose(f);
  return d;
}

void put(std::vector<uint8_t>& b, size_t at, uint32_t v) {
  if (b.size() < at + 4) b.resize(at + 4);
  b[at] = uint8_t(v >> 24);
  b[at + 1] = uint8_t(v >> 16);
  b[at + 2] = uint8_t(v >> 8);
  b[at + 3] = uint8_t(v);
}
}  // namespace

// A container around bare microcode: empty constant table, no definitions,
// `interpolators` generic TEXCOORD interpolators.
std::vector<uint8_t> wrap_ucode(bool pixel, const std::vector<uint8_t>& ucode, uint32_t interpolators,
                                uint32_t position_reg, uint32_t ps_outputs) {
  if (interpolators > 16) interpolators = 16;
  // The generated pixel position replaces the interpolator of its register.
  std::vector<uint32_t> regs;
  for (uint32_t i = 0; i < interpolators; ++i)
    if (!pixel || i != position_reg) regs.push_back(i);
  interpolators = uint32_t(regs.size());
  std::vector<uint8_t> b;
  const size_t table = 0x24, shader = 0x60;
  const size_t list = shader + (pixel ? 0x20 : 0x24);
  const uint32_t virtual_size = uint32_t((list + 4 * interpolators + 15) & ~size_t(15));
  put(b, 0x00, 0x102A1100u | (pixel ? 0u : 1u));
  put(b, 0x04, virtual_size);
  put(b, 0x08, uint32_t(ucode.size()));
  put(b, 0x10, uint32_t(table));
  put(b, 0x14, 0);  // no definition table
  put(b, 0x18, uint32_t(shader));
  // ConstantTableContainer: size, then ConstantTable with no constants.
  put(b, table + 0x00, 0x1C);
  put(b, table + 0x04, 0x1C);
  put(b, table + 0x10, 0);  // constants
  // Shader.
  put(b, shader + 0x00, 0);  // microcode right after the virtual part
  put(b, shader + 0x04, uint32_t(ucode.size()));
  put(b, shader + 0x0C, (position_reg & 0xFFu) << 8);
  put(b, shader + 0x14, interpolators << 5);
  if (pixel) {
    put(b, shader + 0x18, 0);
    put(b, shader + 0x1C, ps_outputs);
  } else {
    put(b, shader + 0x18, 0);  // field18: vertex elements start at index 0
    put(b, shader + 0x1C, 0);  // no vertex elements
    put(b, shader + 0x20, 0);
  }
  for (uint32_t i = 0; i < interpolators; ++i)  // usageIndex i, TexCoord (5), register i
    put(b, list + 4 * i, regs[i] | (5u << 4) | (regs[i] << 8));
  b.resize(virtual_size, 0);
  b.insert(b.end(), ucode.begin(), ucode.end());
  return b;
}

// ---- Control flow -------------------------------------------------------------------------
// For a shader with jumps the recompiler writes a loop around a switch over a
// program counter. Every register then lives across the whole loop, which made
// GPUs run such pixel shaders many times slower than they need to. The jumps
// come from if/else and loops: this puts those back. Forward jumps that do not
// nest become guarded blocks; anything else keeps the switch.
struct Block {
  std::string code;       // without the jump that ends it
  std::string condition;  // jump taken when true ("": always)
  int target = -1;        // block jumped to, -1: falls through
  bool ends = false;      // leaves the shader
};

bool ends_with(const std::string& s, const std::string& t) {
  return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}

bool nest(const std::vector<Block>& b, int lo, int hi, std::string& out) {
  for (int i = lo; i < hi;) {
    const Block& k = b[size_t(i)];
    out += k.code;
    if (k.ends) return i + 1 == hi && hi == int(b.size());
    if (k.target < 0) {
      if (ends_with(k.code, "\t\t\taL = 0;\n")) {
        int j = i + 1;
        while (j < hi && b[size_t(j)].target != i + 1) ++j;
        if (j == hi || b[size_t(j)].condition.empty()) return false;
        out += "\t\t\tdo {\n";
        if (!nest(b, i + 1, j, out)) return false;
        out += b[size_t(j)].code + "\t\t\t} while (" + b[size_t(j)].condition + ");\n";
        i = j + 1;
      } else {
        ++i;
      }
      continue;
    }
    if (k.target <= i || k.target > hi) return false;
    if (k.condition.empty()) {
      if (k.target != i + 1) return false;
      ++i;
      continue;
    }
    out += "\t\t\tif (!(" + k.condition + ")) {\n";
    const int last = k.target - 1;
    const Block& e = b[size_t(last)];
    if (last > i && e.condition.empty() && e.target > k.target && e.target <= hi) {  // if / else
      if (!nest(b, i + 1, last, out)) return false;
      out += e.code + "\t\t\t} else {\n";
      if (!nest(b, k.target, e.target, out)) return false;
      i = e.target;
    } else {
      if (!nest(b, i + 1, k.target, out)) return false;
      i = k.target;
    }
    out += "\t\t\t}\n";
  }
  return true;
}

void structure_flow(std::string& s) {
  const std::string head = "\n\tuint pc = 0;\n\twhile (true)\n\t{\n\t\tswitch (pc)\n\t\t{\n";
  const std::string tail = "\t\t\tbreak;\n\t\t}\n\t\tbreak;\n\t}\n";
  const size_t at = s.find(head), end = s.rfind(tail);
  if (at == std::string::npos || end == std::string::npos) return;
  std::vector<Block> blocks;
  size_t p = at + head.size();
  while (p < end) {
    const std::string label = "\t\tcase " + std::to_string(blocks.size()) + ":\n";
    if (s.compare(p, label.size(), label) != 0) return;
    p += label.size();
    size_t q = s.find("\t\tcase " + std::to_string(blocks.size() + 1) + ":\n", p);
    if (q == std::string::npos || q > end) q = end;
    Block b;
    b.code = s.substr(p, q - p);
    p = q;
    const std::string go = "continue;\n";
    size_t j = b.code.rfind("pc = ");
    if (j != std::string::npos) {
      b.target = std::atoi(b.code.c_str() + j + 5);
      if (ends_with(b.code, "\t\t\t\tcontinue;\n\t\t\t}\n")) {
        const size_t c = b.code.rfind("if (", j), e = b.code.find(")\n", c);
        if (c == std::string::npos || e == std::string::npos) return;
        b.condition = b.code.substr(c + 4, e - c - 4);
        b.code.resize(b.code.rfind('\n', c) == std::string::npos ? 0 : b.code.rfind('\n', c) + 1);
      } else if (ends_with(b.code, go)) {
        b.code.resize(j);
        b.code.resize(b.code.rfind('\n') == std::string::npos ? 0 : b.code.rfind('\n') + 1);
      } else {
        return;
      }
      if (b.code.find("pc = ") != std::string::npos) return;
    } else if (ends_with(b.code, "\t\t\tbreak;\n")) {
      b.ends = true;
      b.code.resize(b.code.size() - 10);
    }
    blocks.push_back(std::move(b));
  }
  // Padding after the end.
  while (!blocks.empty() && !blocks.back().ends && blocks.back().target < 0 &&
         blocks.back().code.find_first_not_of(" \t\n") == std::string::npos)
    blocks.pop_back();
  std::string flat;
  if (!nest(blocks, 0, int(blocks.size()), flat)) {
    flat = "\n\tint pc = 0;\n";
    for (size_t i = 0; i < blocks.size(); ++i) {
      const Block& b = blocks[i];
      if ((b.target >= 0 && b.target <= int(i)) || (b.ends && i + 1 != blocks.size()) ||
          ends_with(b.code, "\t\t\taL = 0;\n"))
        return;
      flat += "\t\t\tif (pc <= " + std::to_string(i) + ") {\n" + b.code;
      if (b.target >= 0)
        flat += (b.condition.empty() ? std::string("\t\t\t") : "\t\t\tif (" + b.condition + ") ") +
                "pc = " + std::to_string(b.target) + ";\n";
      flat += "\t\t\t}\n";
    }
  }
  s.replace(at, end + tail.size() - at, "\n" + flat);
}

// The recompiler declares all sixteen interpolators and two colours in every shader. Every
// one that leaves a vertex shader costs the GPU, for each vertex, more than the game's
// own vertex work: only the first `count` stay in the signature.
void trim_signature(std::string& s, bool pixel, uint32_t count) {
  std::string zeros;
  auto drop = [&](const std::string& name, const std::string& semantic) {
    const std::string full = (pixel ? "i" : "o") + name;
    const std::string line = std::string(pixel ? "\tin" : "\tout") + " float4 " + full + " : " + semantic;
    const size_t at = s.find(line);
    if (at == std::string::npos) return;
    if (s.compare(at + line.size(), 2, ",\n") == 0) s.erase(at, line.size() + 2);
    else s.erase(s.rfind(',', at), at + line.size() - s.rfind(',', at));  // the last one: the comma before it goes
    if (pixel) {
      if (s.find(full, at) != std::string::npos) zeros += "static const float4 " + full + " = 0.0;\n";
    } else {
      const size_t first = s.find("\t" + full + " = 0.0;\n", at);
      if (first != std::string::npos) s.insert(first + 1, "float4 ");
    }
  };
  for (uint32_t i = count; i < 16; ++i) drop("TexCoord" + std::to_string(i), "TEXCOORD" + std::to_string(i));
  drop("Color0", "COLOR0");
  drop("Color1", "COLOR1");
  if (zeros.empty()) return;
  const size_t body = s.find("void main("), attribute = s.rfind("[shader(", body);  // on the line before
  s.insert(attribute == std::string::npos ? body : attribute, zeros);
}

// Bare microcode to HLSL. `include`: text put at its start. interp: how many interpolators
// the pixel shader reads. A vertex shader exports all sixteen, or with kTrim that many.
constexpr uint32_t kTrim = 1u << 29;
std::string translate_ucode(bool pixel, const std::vector<uint8_t>& ucode, uint32_t interp, uint32_t pos,
                            std::string_view include) {
  const bool trim = pixel || (interp & kTrim);
  const uint32_t count = std::min(interp & 0xFFu, 16u);
  interp = pixel ? count : 16u;
  // Pixel outputs: all four colours; depth too if the first pass writes it.
  std::vector<uint8_t> bin = wrap_ucode(pixel, ucode, interp, pos, 0xF);
  if (pixel) {
    ShaderRecompiler probe;
    probe.recompile(bin.data(), "");
    if (probe.out.find("oDepth") != std::string::npos) bin = wrap_ucode(pixel, ucode, interp, pos, 0x1F);
  }
  ShaderRecompiler r;
  r.recompile(bin.data(), include);
  structure_flow(r.out);
  if (trim) trim_signature(r.out, pixel, count);
  // The pixel position in the game's pixels, however large the target is (wos_pixel).
  const std::string position = "(iPos.xy - 0.5)";
  for (std::size_t at = 0; (at = r.out.find(position, at)) != std::string::npos;) r.out.replace(at, position.size(), "wos_pixel(iPos.xy)");
  return std::move(r.out);
}

#if !defined(WOS_TRANSLATOR_LIBRARY)
int main(int argc, char** argv) {
  std::vector<uint8_t> bin;
  const char *out_path = nullptr, *inc_path = nullptr;
  if (argc >= 6 && std::strcmp(argv[1], "--ucode") == 0) {
    const bool pixel = std::strcmp(argv[2], "ps") == 0;
    auto ucode = read_file(argv[3]);
    if (ucode.empty()) {
      std::fprintf(stderr, "cannot read %s\n", argv[3]);
      return 1;
    }
    const uint32_t interp = argc > 6 ? uint32_t(std::strtoul(argv[6], nullptr, 0)) : 16u;
    const uint32_t pos = argc > 7 ? uint32_t(std::strtoul(argv[7], nullptr, 0)) : 0xFFu;
    out_path = argv[4];
    inc_path = argv[5];
    const auto inc = read_file(inc_path);
    if (inc.empty()) {
      std::fprintf(stderr, "cannot read input\n");
      return 1;
    }
    const std::string hlsl = translate_ucode(pixel, ucode, interp, pos, {reinterpret_cast<const char*>(inc.data()), inc.size()});
    FILE* o = std::fopen(out_path, "wb");
    if (!o) return 1;
    std::fwrite(hlsl.data(), 1, hlsl.size(), o);
    std::fclose(o);
    return 0;
  } else if (argc >= 4) {
    bin = read_file(argv[1]);
    out_path = argv[2];
    inc_path = argv[3];
  } else {
    std::fprintf(stderr,
                 "usage: %s container.bin out.hlsl include.hlsli\n"
                 "       %s --ucode vs|ps ucode.bin out.hlsl include.hlsli [interpolators] [ps_position_reg]\n",
                 argv[0], argv[0]);
    return 2;
  }
  auto inc = read_file(inc_path);
  if (bin.empty() || inc.empty()) {
    std::fprintf(stderr, "cannot read input\n");
    return 1;
  }
  ShaderRecompiler r;
  r.recompile(bin.data(), std::string_view(reinterpret_cast<const char*>(inc.data()), inc.size()));
  structure_flow(r.out);
  FILE* o = std::fopen(out_path, "wb");
  if (!o) return 1;
  std::fwrite(r.out.data(), 1, r.out.size(), o);
  std::fclose(o);
  std::printf("%s %s %zu\n", out_path, r.isPixelShader ? "pixel" : "vertex", r.out.size());
  return 0;
}
#endif  // WOS_TRANSLATOR_LIBRARY
