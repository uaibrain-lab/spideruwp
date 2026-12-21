// SPDX-License-Identifier: MIT
// wcap_replay_d3d12: draws a WCAP1 frame capture with Direct3D 12 (the API of
// the Xbox UWP host, through wos_d3d12_renderer) and writes the frame's last
// resolve as a PNG.
//
//   wcap_replay_d3d12 capture.wcap shader_dir out.png [--dump dir] [--stop n] [--warp]
//                     [--cache] [--repeat n] [--present WxH]
//
// shader_dir holds vs_NNN.dxil / ps_NNN.dxil (capture shader ids) and
// rectlist_gs.dxil, built from the same HLSL as the Vulkan replay
// (tools/render/compile_capture_shaders.sh). With --cache it is the shader
// cache of tools/render/wos_live.py instead (shaders named by their
// microcode); shaders missing from it are left in shader_dir/pending.
// --repeat draws the frame again n times with the same renderer, as a host
// does from frame to frame; --present draws the result through the host's
// present step into a WxH picture. --warp uses Microsoft's software rasterizer.
// WOS_REPLAY_EXPOSURE scales HDR pictures; WOS_REPLAY_ONE_PASS draws one pass.
#include "wos_d3d12_renderer.h"

#include "../boot_probe/xenos_texture.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

using namespace wos_replay;
using namespace wos_render;

int main(int argc, char** argv) {
  if (argc < 4) {
    std::fprintf(stderr,
                 "usage: %s capture.wcap shader_dir out.png [--dump dir] [--stop n] [--warp] [--cache] "
                 "[--repeat n] [--present WxH]\n",
                 argv[0]);
    return 2;
  }
  const char* dump = nullptr;
  std::size_t stop = ~std::size_t(0);
  bool warp = false, cache = false;
  int repeat = 0;
  unsigned pw = 0, ph = 0;
  for (int i = 4; i < argc; ++i) {
    if (std::strcmp(argv[i], "--dump") == 0 && i + 1 < argc) dump = argv[++i];
    else if (std::strcmp(argv[i], "--stop") == 0 && i + 1 < argc) stop = std::strtoull(argv[++i], nullptr, 10);
    else if (std::strcmp(argv[i], "--warp") == 0) warp = true;
    else if (std::strcmp(argv[i], "--cache") == 0) cache = true;
    else if (std::strcmp(argv[i], "--repeat") == 0 && i + 1 < argc) repeat = std::atoi(argv[++i]);
    else if (std::strcmp(argv[i], "--present") == 0 && i + 1 < argc) std::sscanf(argv[++i], "%ux%u", &pw, &ph);
  }
  auto cap = std::make_unique<Capture>();
  if (!load_capture(argv[1], *cap, false)) {
    std::fprintf(stderr, "cannot read %s\n", argv[1]);
    return 1;
  }
  const char* ex = std::getenv("WOS_REPLAY_EXPOSURE");
  const float exposure = ex ? float(std::atof(ex)) : 1.0f;
  std::unique_ptr<ShaderSource> shaders;
  if (cache) shaders = std::make_unique<ShaderCache>(argv[2]);
  else shaders = std::make_unique<ShaderDirectory>(argv[2]);
  D3D12Renderer renderer(*shaders, warp);
  const int passes = std::getenv("WOS_REPLAY_ONE_PASS") ? 1 : 2;
  for (int n = 0; n <= repeat; ++n) {
    // The first time with two passes (a capture alone has no earlier frame to
    // take resolved textures from); repeats with one, as a host draws.
    renderer.frame(*cap, n == 0 ? passes : 1, stop);
    const FrameStats& s = renderer.stats();
    std::fprintf(stderr,
                 "[replay] frame %u%s: %u draws drawn, %u resolves, skipped %u point lists and %u others, "
                 "%u without shaders; %u textures (%u fallbacks); %u memory blocks (%llu KB) uploaded\n",
                 cap->frame, n ? " (again)" : "", s.drawn, s.resolves, s.skipped_points, s.skipped_other,
                 s.missing_shader, s.textures, s.texture_fallbacks, s.blocks,
                 static_cast<unsigned long long>(s.block_bytes >> 10));
  }
  if (cache) {
    const unsigned pending = static_cast<ShaderCache&>(*shaders).pending();
    if (pending) std::fprintf(stderr, "[replay] %u shaders not in the cache yet (left in %s/pending)\n", pending, argv[2]);
  }
  if (dump) {
    for (std::uint32_t a : renderer.resolve_addresses()) {
      std::uint32_t w = 0, h = 0;
      const auto px = renderer.read_resolve(a, w, h, exposure);
      if (px.empty()) continue;
      char name[512];
      std::snprintf(name, sizeof name, "%s/resolve_%08X_%ux%u.png", dump, a, w, h);
      xenos::write_png(name, px, w, h);
    }
  }
  std::uint32_t address = 0, w = 0, h = 0;
  if (!renderer.picture(address, w, h)) {
    std::fprintf(stderr, "[replay] the frame has no resolve\n");
    return 1;
  }
  std::vector<std::uint32_t> px;
  if (pw && ph) {
    px = renderer.present_offscreen(pw, ph, exposure);
    w = pw;
    h = ph;
  } else {
    px = renderer.read_resolve(address, w, h, exposure);
  }
  if (px.empty() || !xenos::write_png(argv[3], px, w, h)) {
    std::fprintf(stderr, "[replay] cannot write %s\n", argv[3]);
    return 1;
  }
  std::fprintf(stderr, "[replay] wrote %s (%ux%u, resolve to 0x%08X)\n", argv[3], w, h, address);
  return 0;
}
