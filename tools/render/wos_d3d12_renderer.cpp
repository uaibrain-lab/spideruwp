// SPDX-License-Identifier: MIT
// D3D12Renderer (wos_d3d12_renderer.h): draws Xenos frames with Direct3D 12.
//
// It follows wcap_replay.cpp (Vulkan) step for step: EDRAM targets keyed by
// base, pitch and format; resolves as copies into textures keyed by the copy
// destination (bands of a tiled frame land in their rows); depth resolves as
// R32 textures; quad lists as triangles, rectangle lists through the geometry
// shader; viewport folded into the vertex shader; blend, mask, depth and alpha
// test; 2D textures decoded from memory or taken from resolves. Triangle fans
// become lists (Direct3D 12 has no fans). The binding model is the one in
// wos_xenos_common.hlsli: b0 stage constants, b1 WosState, t0 guest memory,
// t1 in spaces 1..4 the texture tables, s0..s31 the samplers.
//
// From frame to frame it keeps what the console keeps: EDRAM targets, the
// guest memory buffer the vertex shaders read (each frame uploads the blocks it
// recorded), decoded textures (dropped when a block at their address changes)
// and resolves (dropped two frames after their last copy).
#if !defined(_WIN32)
#error Windows SDK required
#endif
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include "wos_d3d12_renderer.h"
#include "wos_texture_pack.h"

#include <d3dcompiler.h>

#include "../boot_probe/xenos_texture.h"
#include "sha1.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace wos_replay;
using namespace wos_render;

namespace {

void check(HRESULT hr, const char* what, int line) {
  if (FAILED(hr)) {
    std::fprintf(stderr, "%s failed: 0x%08lX (line %d)\n", what, static_cast<unsigned long>(hr), line);
    std::exit(1);
  }
}
#define HR(x) check((x), #x, __LINE__)

DXGI_FORMAT color_format(std::uint32_t fmt) {
  switch (fmt) {
    case 0: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case 2: return DXGI_FORMAT_R10G10B10A2_UNORM;
    case 14: return DXGI_FORMAT_R32_FLOAT;
    case 15: return DXGI_FORMAT_R32G32_FLOAT;
    case 4: case 6: return DXGI_FORMAT_R16G16_FLOAT;
    default: return DXGI_FORMAT_R16G16B16A16_FLOAT;
  }
}

std::uint32_t bytes_per_pixel(DXGI_FORMAT f) {
  switch (f) {
    case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R32G32_FLOAT: return 8;
    default: return 4;
  }
}

D3D12_BLEND blend_factor(std::uint32_t f, bool alpha) {
  switch (f) {
    case 0: return D3D12_BLEND_ZERO;
    case 1: return D3D12_BLEND_ONE;
    case 4: return alpha ? D3D12_BLEND_SRC_ALPHA : D3D12_BLEND_SRC_COLOR;
    case 5: return alpha ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_INV_SRC_COLOR;
    case 6: return D3D12_BLEND_SRC_ALPHA;
    case 7: return D3D12_BLEND_INV_SRC_ALPHA;
    case 8: return alpha ? D3D12_BLEND_DEST_ALPHA : D3D12_BLEND_DEST_COLOR;
    case 9: return alpha ? D3D12_BLEND_INV_DEST_ALPHA : D3D12_BLEND_INV_DEST_COLOR;
    case 10: return D3D12_BLEND_DEST_ALPHA;
    case 11: return D3D12_BLEND_INV_DEST_ALPHA;
    case 12: case 14: return D3D12_BLEND_BLEND_FACTOR;  // constant alpha: no separate factor in D3D12
    case 13: case 15: return D3D12_BLEND_INV_BLEND_FACTOR;
    case 16: return D3D12_BLEND_SRC_ALPHA_SAT;
    default: return D3D12_BLEND_ONE;
  }
}

D3D12_BLEND_OP blend_op(std::uint32_t f) {
  switch (f) {
    case 1: return D3D12_BLEND_OP_SUBTRACT;
    case 2: return D3D12_BLEND_OP_MIN;
    case 3: return D3D12_BLEND_OP_MAX;
    case 4: return D3D12_BLEND_OP_REV_SUBTRACT;
    default: return D3D12_BLEND_OP_ADD;
  }
}

D3D12_TEXTURE_ADDRESS_MODE address_mode(std::uint32_t clamp) {
  switch (clamp) {
    case 0: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    case 1: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
    case 6: case 7: return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    default: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  }
}

float half(std::uint16_t h) {
  const std::uint32_t s = (h >> 15) & 1u, e = (h >> 10) & 31u, m = h & 1023u;
  float v;
  if (e == 0) v = std::ldexp(float(m), -24);
  else if (e == 31) v = m ? NAN : INFINITY;
  else v = std::ldexp(float(m | 1024u), int(e) - 25);
  return s ? -v : v;
}

// One texture or render target and the state it is in.
struct Tex {
  ComPtr<ID3D12Resource> res;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;  // the view format
  std::uint32_t width = 0, height = 0;  // in the game's pixels; the resource is `scale` times as large
  float scale = 1.0f;
  std::uint32_t px(std::uint32_t v) const { return std::uint32_t(float(v) * scale + 0.5f); }
  D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
  D3D12_CPU_DESCRIPTOR_HANDLE rtv{}, dsv{}, srv{};  // srv lives in a CPU-only heap
  bool depth = false;
  int slot = -1;  // index of srv in the CPU heap
  std::uint32_t uid = 0;  // a new one per resource: tables are looked up by it
  std::uint32_t guest_base = 0, guest_bytes = 0;  // the memory it was decoded from
  std::uint32_t mips_base = 0, mips_bytes = 0;
  std::uint64_t better = 0;  // the pack has another for it (texture_name), not shown yet
  std::uint32_t swizzle = 0x688;
  bool pooled = false;  // from pooled(): dropped, it is used again
  std::uint32_t writes = 0;  // targets: counts what may have changed the contents
  std::uint32_t from_uid = 0, from_writes = 0;  // resolved ones: the target and contents they are a copy of
  // Targets with several samples per pixel are drawn into `many`; `res` gets one per
  // pixel when it is read (flatten()), and then holds the contents as of `flat_writes`.
  Tex* many = nullptr;
  std::uint32_t flat_writes = 0;
};

// Fast 64-bit hash, eight bytes at a time (same mix as wcap.h's hash64).
// Four independent lanes over 32 bytes at a time: one serial chain is bound by
// multiply latency (~2 GB/s, ~70 ms for a city frame's blocks). Only compared
// with itself in memory (never stored), so its values may change.
std::uint64_t fnv1a(const std::uint8_t* p, std::size_t n) {
  std::uint64_t h = 0x9E3779B97F4A7C15ull ^ n;
  std::size_t i = 0;
  if (n >= 32) {
    std::uint64_t l[4] = {h, h ^ 0x632BE59BD9B4E019ull, h ^ 0x8CB92BA72F3D8DD7ull, h ^ 0xD6E8FEB86659FD93ull};
    for (; i + 32 <= n; i += 32) {
      for (int k = 0; k < 4; ++k) {
        std::uint64_t w;
        std::memcpy(&w, p + i + 8 * k, 8);
        l[k] = (l[k] ^ (w * 0xBF58476D1CE4E5B9ull)) * 0x94D049BB133111EBull;
        l[k] ^= l[k] >> 29;
      }
    }
    for (int k = 0; k < 4; ++k) h = (h ^ l[k]) * 0x94D049BB133111EBull, h ^= h >> 31;
  }
  for (; i + 8 <= n; i += 8) {
    std::uint64_t w;
    std::memcpy(&w, p + i, 8);
    h = (h ^ (w * 0xBF58476D1CE4E5B9ull)) * 0x94D049BB133111EBull;
    h ^= h >> 29;
  }
  for (; i < n; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
  return h ^ (h >> 32);
}

const char* kPresentHlsl = R"(
Texture2D<float4> picture : register(t0);
SamplerState linear_clamp : register(s0);
cbuffer C : register(b0) { float exposure; float3 pad; };
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
V vs(uint id : SV_VertexID) {
  V v;
  v.uv = float2((id << 1) & 2, id & 2);
  v.pos = float4(v.uv * float2(2, -2) + float2(-1, 1), 0, 1);
  return v;
}
float4 ps(V v) : SV_Target { return float4(saturate(picture.Sample(linear_clamp, v.uv).rgb * exposure), 1); }
)";
// The first sample of a depth buffer with several, as the console's depth resolves take.
const char* kFlattenHlsl = R"(
Texture2DMS<float> depth : register(t0);
float ps(float4 pos : SV_Position) : SV_Depth { return depth.Load(int2(pos.xy), 0); }
)";
// Smoke at half the resolution (soft_begin()). `down`: a depth buffer at half size, the
// nearest and the farthest of each four in turn, as on a chessboard. `up`: puts the
// smoke over the picture, from the four texels around with a depth like the pixel's.
const char* kSoftHlsl = R"(
Texture2D<float> depth : register(t0);
Texture2D<float4> smoke : register(t1);
Texture2D<float> small_depth : register(t2);
float down(float4 pos : SV_Position) : SV_Depth {
  int2 p = int2(pos.xy), q = p * 2, last;
  depth.GetDimensions(last.x, last.y);
  last -= 1;
  float a = depth.Load(int3(min(q, last), 0)), b = depth.Load(int3(min(q + int2(1, 0), last), 0));
  float c = depth.Load(int3(min(q + int2(0, 1), last), 0)), d = depth.Load(int3(min(q + int2(1, 1), last), 0));
  return ((p.x + p.y) & 1) ? min(min(a, b), min(c, d)) : max(max(a, b), max(c, d));
}
float4 up(float4 pos : SV_Position) : SV_Target {
  float z = max(depth.Load(int3(pos.xy, 0)), 1e-7);
  int2 last;
  smoke.GetDimensions(last.x, last.y);
  last -= 1;
  float2 at = pos.xy * 0.5 - 0.5, f = frac(at);
  int2 o = int2(floor(at));
  float4 sum = 0;
  float total = 0, any_there = 0;
  for (int i = 0; i < 4; ++i) {
    int2 k = int2(i & 1, i >> 1), t = clamp(o + k, int2(0, 0), last);
    float w = (k.x ? f.x : 1 - f.x) * (k.y ? f.y : 1 - f.y) + 0.001;
    w /= 0.01 + abs(small_depth.Load(int3(t, 0)) / z - 1);  // depth is 1 / distance
    float4 c = smoke.Load(int3(t, 0));
    any_there += dot(c, 1);
    sum += c * w;
    total += w;
  }
  if (any_there == 0) discard;
  return sum / total;
}
)";

// Our own light over the game's (WOS_RENDER_LIGHT, light_scene()). `shade`: how much of
// the surroundings each point sees, on a small picture (kShade), from the depth buffer
// alone (`far` makes it small); `blur` takes the grain out, `put` darkens the picture with it. `grade`: contrast,
// colour and sharpness of the finished picture, before the game draws its panel.
const char* kLightHlsl = R"(
Texture2D<float> depth : register(t0);
Texture2D<float2> shade_in : register(t1);
Texture2D<float4> picture : register(t2);
cbuffer C : register(b0) {
  float2 size, view;          // the pass's target in pixels; half the view's width and height at distance 1
  float radius, strength, contrast, colour;
  float sharp, show, light, warm;
};
float far(float4 pos : SV_Position) : SV_Target {
  float2 full;
  depth.GetDimensions(full.x, full.y);
  return 1 / max(depth.Load(int3(pos.xy / size * full, 0)), 1e-7);  // depth is 1 / distance
}
float3 place(int2 q) {  // here `depth` is what `far` made
  q = clamp(q, int2(0, 0), int2(size) - 1);
  float d = depth.Load(int3(q, 0));
  return float3(((q + 0.5) / size * 2 - 1) * float2(1, -1) * view * d, d);
}
float2 shade(float4 pos : SV_Position) : SV_Target {
  int2 q = int2(pos.xy);
  float3 p = place(q);
  if (p.z > 1e6) return float2(1, 6e4);  // sky
  float3 l = p - place(q - int2(1, 0)), r = place(q + int2(1, 0)) - p;
  float3 u = p - place(q - int2(0, 1)), d = place(q + int2(0, 1)) - p;
  float3 n = normalize(cross(abs(l.z) < abs(r.z) ? l : r, abs(u.z) < abs(d.z) ? u : d));
  if (dot(n, p) > 0) n = -n;
  float reach = min(radius / p.z / view.y * size.y * 0.5, size.y * 0.2);
  if (reach < 1) return float2(1, p.z);
  int2 c = int2(pos.xy) & 3;
  float turn = ((c.x * 4 + c.y * 7 + (c.x ^ c.y) * 5) & 15) / 16.0;
  const int N = 10;
  float sum = 0, rr = radius * radius;
  for (int i = 0; i < N; ++i) {
    float t = (i + 0.3 + 0.6 * turn) / N, w = (t * 3.0 + turn) * 6.2831853;
    float2 s; sincos(w, s.x, s.y);
    float3 v = place(q + int2(s * t * t * reach + sign(s))) - p;
    float vv = dot(v, v), f = max(0, 1 - vv / rr);
    sum += f * max(0, dot(v, n) - 0.004 * p.z) / sqrt(vv + 1e-6 * rr);
  }
  return float2(saturate(1 - 2.0 * sum / N), p.z);
}
float2 blur(float4 pos : SV_Position) : SV_Target {
  int2 q = int2(pos.xy), last = int2(size) - 1;
  float2 at = shade_in.Load(int3(q, 0));
  float sum = 0, total = 0;
  for (int y = -2; y < 2; ++y)
    for (int x = -2; x < 2; ++x) {
      float2 s = shade_in.Load(int3(clamp(q + int2(x, y), int2(0, 0), last), 0));
      float w = max(1e-3, 1 - abs(s.y / at.y - 1) * 25);
      sum += s.x * w;
      total += w;
    }
  return float2(sum / total, at.y);
}
float4 put(float4 pos : SV_Position) : SV_Target {
  float z = depth.Load(int3(pos.xy, 0));
  int2 last;
  shade_in.GetDimensions(last.x, last.y);
  float2 at = pos.xy / size * last - 0.5, f = frac(at);
  last -= 1;
  int2 o = int2(floor(at));
  float sum = 0, total = 0;
  for (int i = 0; i < 4; ++i) {
    int2 k = int2(i & 1, i >> 1);
    float2 s = shade_in.Load(int3(clamp(o + k, int2(0, 0), last), 0));
    float w = ((k.x ? f.x : 1 - f.x) * (k.y ? f.y : 1 - f.y) + 0.001) / (0.01 + abs(s.y * z - 1));
    sum += s.x * w;
    total += w;
  }
  float v = pow(saturate(sum / total), strength);
  if (z < 1e-6) v = 1;
  return float4(v.xxx, 1);
}
float4 grade(float4 pos : SV_Position) : SV_Target {
  int2 q = int2(pos.xy), last = int2(size) - 1;
  float3 c = picture.Load(int3(q, 0)).rgb;
  [branch] if (sharp > 0) {
    float3 n = picture.Load(int3(q.x, max(q.y - 1, 0), 0)).rgb, s = picture.Load(int3(q.x, min(q.y + 1, last.y), 0)).rgb;
    float3 e = picture.Load(int3(min(q.x + 1, last.x), q.y, 0)).rgb, w = picture.Load(int3(max(q.x - 1, 0), q.y, 0)).rgb;
    // Sharper where there is room for it, so that hard edges get no halo.
    float3 lo = min(c, min(min(n, s), min(e, w))), hi = max(c, max(max(n, s), max(e, w)));
    float3 k = -sharp * 0.2 * sqrt(saturate(min(lo, 1 - hi) / max(hi, 1e-3)));
    c = saturate((c + (n + s + e + w) * k) / (1 + 4 * k));
  }
  c = 1 - pow(1 - c, 1 + light);  // the middle lighter; black and white stay
  float y = dot(c, float3(0.299, 0.587, 0.114));
  c *= lerp(float3(1 - warm * 0.5, 1, 1 + warm), float3(1 + warm, 1, 1 - warm), smoothstep(0.1, 0.6, y));
  float y2 = lerp(y, y * y * (3 - 2 * y), contrast);
  c *= y2 / max(y, 1e-4);
  float most = max(c.r, max(c.g, c.b)), least = min(c.r, min(c.g, c.b));
  c = lerp(y2.xxx, c, 1 + colour * (1 - (most - least)));  // the pale colours more than the strong
  return float4(saturate(c), 1);
}
)";

}  // namespace

namespace wos_render {

std::FILE* (*texture_file_open)(const std::string&) = nullptr;

using Stats = FrameStats;

struct D3D12Renderer::Impl {
  template <std::size_t N>
  using TableKey = std::array<std::uint32_t, N>;
  struct TableHash {
    template <std::size_t N>
    std::size_t operator()(const std::array<std::uint32_t, N>& k) const {
      std::uint64_t h = 0;
      for (std::size_t i = 0; i < N; i += 2) {
        h = (h ^ (k[i] | std::uint64_t(i + 1 < N ? k[i + 1] : 0u) << 32)) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 32;
      }
      return std::size_t(h);
    }
  };

  Impl(ShaderSource& src, bool warp) : src_(src), warp_(warp) {
    init_device();
    setup();
    submit();
  }
  ~Impl() {
    {
      std::lock_guard<std::mutex> g(jobs_lock_);
      jobs_stop_ = true;
    }
    jobs_ready_.notify_all();
    for (auto& w : job_workers_) w.join();
    wait_idle();  // the GPU may still use what goes away here
    CloseHandle(event_);
  }

  static double ms_since(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
  }

  void frame(const Capture& cap, int passes, std::size_t stop, const std::uint8_t* live) {
    cap_ = &cap;
    live_ = live;
    auto t0 = std::chrono::steady_clock::now();
    begin_frame();
    stats_.ms_upload = ms_since(t0) - stats_.ms_gpu;  // it also waits for a free context
    for (int pass = 0; pass < passes; ++pass) {
      if (pass)  // as a new frame starts (begin_frame)
        for (auto& kv : targets_) clear_target(kv.second);
      std::vector<std::uint32_t> regs = cap.regs0;
      t0 = std::chrono::steady_clock::now();
      const double tex_before = stats_.ms_textures;
      slots_dirty_ = ~0u;
      vs_const_at_ = ps_const_at_ = state_at_ = 0;
      for (std::size_t i = 0; i < cap.draws.size() && i < stop; ++i) {
        const Draw& d = cap.draws[i];
        draw_no_ = i;
        for (const auto& c : d.changes) {
          if (c.first >= regs.size() || regs[c.first] == c.second) continue;
          regs[c.first] = c.second;
          // What the last draw set up and this one can no longer share.
          if (c.first - ALU_CONSTANTS < 0x400u) vs_const_at_ = 0;
          else if (c.first - ALU_CONSTANTS < 0x800u) ps_const_at_ = 0;
          else if (c.first - FETCH_CONSTANTS < 192u) slots_dirty_ |= 1u << ((c.first - FETCH_CONSTANTS) / 6);
        }
        if (i < bands_.size() && bands_[i].skip) continue;
        if (i < bands_.size() && bands_[i].bottom) {  // the first band stands for all of them
          const std::uint32_t br = regs[PA_SC_WINDOW_SCISSOR_BR], ctl = regs[RB_COPY_CONTROL];
          regs[PA_SC_WINDOW_SCISSOR_BR] = (br & 0xFFFFu) | bands_[i].bottom << 16;
          regs[RB_COPY_CONTROL] = ctl & ~0x300u;  // it clears for the next band
          draw(d, regs);
          regs[PA_SC_WINDOW_SCISSOR_BR] = br;
          regs[RB_COPY_CONTROL] = ctl;
          continue;
        }
        draw(d, regs);
      }
      stats_.ms_draws += ms_since(t0) - (stats_.ms_textures - tex_before);
      if (pass + 1 < passes) {
        Stats keep = stats_;
        stats_ = Stats{};
    pipeline_wait_ = kPipelineWaitMs;
        stats_.textures = keep.textures;
        stats_.texture_fallbacks = keep.texture_fallbacks;
        stats_.blocks = keep.blocks;
        stats_.block_bytes = keep.block_bytes;
        stats_.ms_upload = keep.ms_upload;
      }
      if (pass + 1 < passes) submit();  // keeps the upload rings small between passes
    }
    soft_store();
    if (gpu_prof_) {
      mark("end");
      mark_label_.clear();
      list_->ResolveQueryData(mark_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, context_ * kMarks,
                              UINT(marks_[context_].size()), mark_data_.Get(), context_ * kMarks * 8);
      for (UINT i = 0; i < marks_[context_].size(); ++i)
        if (marks_[context_][i] != "end")
          list_->ResolveQueryData(work_heap_.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, context_ * kMarks + i, 1,
                                  work_data_.Get(),
                                  (context_ * kMarks + i) * sizeof(D3D12_QUERY_DATA_PIPELINE_STATISTICS));
    }
    list_->EndQuery(queries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, context_ * 2 + 1);
    list_->ResolveQueryData(queries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, context_ * 2, 2, query_data_.Get(),
                            context_ * 16);
    ctx().timed = true;
    flush();  // the GPU starts while the caller presents and takes the next frame
    cap_ = nullptr;
    mem_index_.clear();
    ++frame_no_;
  }

  // Per-frame state: descriptor tables, shader ids of this capture, planned
  // target heights; the frame's memory blocks go to the GPU buffer and replace
  // decoded textures at their addresses.
  void begin_frame() {
    stats_ = Stats{};
    next_context();
    list_->EndQuery(queries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, context_ * 2);
    mark("clears and memory");
    gpu_srv_count_ = context_ * (kGpuSrvs / kContexts);
    srv_tables_.clear();
    shader_ids_.clear();
    last_resolve_ = 0;
    light_done_ = grade_done_ = false;
    scene_uid_ = grade_uid_ = 0;
    planned_.clear();
    planned_loose_.clear();
    planned_width_.clear();
    last_use_.clear();
    plan_heights();
    // Every frame starts from cleared targets, as a capture replayed alone does:
    // the console's EDRAM keeps its contents, but clears the game makes in ways
    // not reproduced yet would otherwise leave earlier frames showing through.
    for (auto& kv : targets_) clear_target(kv.second);
    for (auto it = resolved_.begin(); it != resolved_.end();) {
      if (resolve_frame_[it->first] + 2 < frame_no_) {
        drop_subs(it->first);
        drop(it->second);
        resolve_frame_.erase(it->first);
        it = resolved_.erase(it);
      } else {
        ++it;
      }
    }
    trim_pool();
    mem_index_.clear();
    bool copying = false;
    page_dirty_.assign(kMemorySize >> 12, 0);
    page_changed_.resize(kMemorySize >> 12);
    ++lookups_;  // textures and targets of the last frame may be gone
    for (const Block& b : cap_->blocks) {
      if (!b.size) continue;
      mem_index_[b.address] = &b;
      const std::uint8_t* data = &cap_->bytes[b.at];
      if (!live_) {  // a whole capture; a host's frames hold only what changed
        const std::uint64_t h = fnv1a(data, b.size) ^ b.size;
        auto& known = block_hash_[std::make_pair(b.address, b.size)];
        if (known == h) continue;
        known = h;
      }
      ++stats_.blocks;
      stats_.block_bytes += b.size;
      std::fill(page_dirty_.begin() + (b.address >> 12), page_dirty_.begin() + ((b.address + b.size - 1) >> 12) + 1,
                std::uint8_t(1));
      std::fill(page_changed_.begin() + (b.address >> 12), page_changed_.begin() + ((b.address + b.size - 1) >> 12) + 1,
                frame_no_);
      if (!copying) {
        barrier(shared_.Get(), kSharedState, D3D12_RESOURCE_STATE_COPY_DEST);
        copying = true;
      }
      for (std::uint32_t done = 0; done < b.size;) {
        const std::uint32_t n = std::min<std::uint32_t>(b.size - done, kUploadSize / 4);
        const D3D12_GPU_VIRTUAL_ADDRESS src = upload(data + done, n, 16);
        list_->CopyBufferRegion(shared_.Get(), b.address + done, ctx().upload.Get(), src - ctx().upload->GetGPUVirtualAddress(),
                                n);
        done += n;
      }
    }
    if (copying) {
      barrier(shared_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kSharedState);
      drop_stale(textures_);
      drop_stale(cubes_);
    }
    better_textures();
  }

  // ---- Better textures (wos_texture_pack.h) -------------------------------------------------
  static constexpr D3D12_RESOURCE_STATES kTextureRead = D3D12_RESOURCE_STATES(
      unsigned(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) | unsigned(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE));
  void view_texture(const Tex& t, std::uint32_t mips) {
    D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = t.format;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    const std::uint32_t s = t.swizzle;  // D3D12 has the same codes: 0-3, 4 zero, 5 one
    sd.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(s & 7u, s >> 3 & 7u, s >> 6 & 7u, s >> 9 & 7u);
    sd.Texture2D.MipLevels = mips;
    device_->CreateShaderResourceView(t.res.Get(), &sd, t.srv);
  }
  void put_better(Tex& t, const TexturePack::Loaded& l) {
    if (t.res) ctx().retired.push_back(t.res);
    t.res = l.texture;
    t.format = DXGI_FORMAT(l.entry.format);
    t.state = kTextureRead;
    t.uid = ++next_uid_;
    t.better = 0;
    view_texture(t, l.entry.mips);
  }
  // Records the copies of those read from disk and shows them.
  void better_textures() {
    if (!pack_.active()) return;
    unsigned came = 0;
    pack_.collect(
        frame_no_, 12u << 20,
        [&](TexturePack::Loaded& l) {
          for (UINT i = 0; i < l.levels.size(); ++i) {
            D3D12_TEXTURE_COPY_LOCATION s{}, d{};
            s.pResource = l.upload.Get();
            s.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            s.PlacedFootprint = l.levels[i];
            d.pResource = l.texture.Get();
            d.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            d.SubresourceIndex = i;
            list_->CopyTextureRegion(&d, 0, 0, 0, &s, nullptr);
          }
          barrier(l.texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kTextureRead);
          ctx().retired.push_back(l.upload);
          l.upload.Reset();
          ++came;
        },
        [&](const ComPtr<ID3D12Resource>& r) { ctx().retired.push_back(r); });
    if (!came) return;
    for (auto& kv : textures_)
      if (kv.second && kv.second->better)
        if (const TexturePack::Loaded* l = pack_.find(kv.second->better, frame_no_)) put_better(*kv.second, *l);
  }
  // WOS_TEXTURE_DUMP=<dir>: each compressed texture the game shows, as a .dds
  // named by what it holds, for scripts/texture_pack.py.
  void dump_texture(std::uint64_t name, const xenos::TextureInfo& t, const std::vector<std::uint8_t>& blocks) {
    if (dumped_.insert(name).second) write_dds(dump_dir_, name, t.format, t.width, t.height, blocks);
  }

  // Drops the decoded textures whose memory changed.
  template <class Map>
  void drop_stale(Map& map) {
    for (auto it = map.begin(); it != map.end();) {
      bool stale = false;
      auto changed = [&](std::uint32_t base, std::uint32_t bytes) {
        if (!bytes) return;
        const std::uint32_t last = std::min(base + bytes - 1, kMemorySize - 1) >> 12;
        for (std::uint32_t p = base >> 12; p <= last && !stale; ++p) stale = page_dirty_[p] != 0;
      };
      if (const Tex* t = it->second.get()) {
        changed(t->guest_base, t->guest_bytes);
        changed(t->mips_base, t->mips_bytes);
      }
      if (stale) {
        drop(*it->second);
        it = map.erase(it);
      } else {
        ++it;
      }
    }
  }

  void barrier(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.StateBefore = from;
    b.Transition.StateAfter = to;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    list_->ResourceBarrier(1, &b);
  }

  // Guest memory as the frame recorded it (the last block recorded at an address wins).
  const Block* find_block(std::uint32_t a) const {
    auto it = mem_index_.upper_bound(a);
    for (int step = 0; step < 16 && it != mem_index_.begin(); ++step) {
      --it;
      if (a < it->first + it->second->size) return it->second;
    }
    return nullptr;
  }
  void read_guest(std::uint32_t a, std::uint8_t* dst, std::uint32_t n) const {
    while (n) {
      a &= 0x1FFFFFFFu;
      const Block* b = find_block(a);
      if (!b) {
        // Up to the next block: live guest memory, or zeros.
        auto next = mem_index_.upper_bound(a);
        std::uint32_t take = n;
        if (next != mem_index_.end()) take = std::min<std::uint32_t>(take, next->first - a);
        take = std::min<std::uint32_t>(take, kMemorySize - a);
        if (live_) std::memcpy(dst, live_ + a, take);
        else std::memset(dst, 0, take);
        dst += take;
        a += take;
        n -= take;
        continue;
      }
      const std::uint32_t off = a - b->address, take = std::min(n, b->size - off);
      std::memcpy(dst, &cap_->bytes[b->at + off], take);
      dst += take;
      a += take;
      n -= take;
    }
  }

  // Decodes a texture from one copy of its bytes (one lookup instead of one per block of texels).
  std::vector<std::uint32_t> decode_texture(const xenos::TextureInfo& t, std::uint32_t bytes) {
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<std::uint8_t> copy(bytes);
    read_guest(t.base, copy.data(), bytes);
    auto px = xenos::decode(t, [&](std::uint32_t a, std::uint8_t* dst, std::uint32_t n) {
      const std::uint64_t off = std::uint64_t(a) - t.base;
      if (a >= t.base && off + n <= copy.size()) std::memcpy(dst, &copy[std::size_t(off)], n);
      else read_guest(a, dst, n);
    });
    stats_.ms_textures += ms_since(t0);
    ++stats_.decoded;
    return px;
  }

  // Frees a texture's view slot; the resource lives until the next submit.
  void drop(Tex& t) {
    if (t.pooled && t.res) {
      pool_.push_back({frame_no_, t});
      t = Tex{};
      return;
    }
    if (t.slot >= 0) free_slots_.push_back(std::uint32_t(t.slot));
    t.slot = -1;
    if (t.rtv.ptr) free_rtvs_.push_back(t.rtv);
    if (t.dsv.ptr) free_dsvs_.push_back(t.dsv);
    t.rtv = t.dsv = {};
    auto whole = depth_copies_.find(t.res.Get());
    if (t.res && whole != depth_copies_.end()) {
      Tex w = whole->second;
      depth_copies_.erase(whole);
      drop(w);
    }
    if (t.res) ctx().retired.push_back(t.res);
    t.res.Reset();
  }
  // A texture that resolves are copied to. The game resolves several sizes to
  // the same addresses in turn, every frame: making new ones each time cost
  // milliseconds of both processors. All work goes to one queue in order, so a
  // dropped one can be written again at once.
  // Targets come from here too: a resolve can take a target's texture (resolve()).
  enum class Use { kCopy, kColor, kDepth };
  static Use use_of(const Tex& t) { return t.rtv.ptr ? Use::kColor : t.dsv.ptr ? Use::kDepth : Use::kCopy; }
  Tex pooled(Use use, std::uint32_t w, std::uint32_t h, DXGI_FORMAT view, float scale) {
    for (std::size_t i = pool_.size(); i-- > 0;) {
      const Tex& p = pool_[i].second;
      if (p.width != w || p.height != h || p.format != view || p.scale != scale || use_of(p) != use) continue;
      Tex t = p;
      pool_.erase(pool_.begin() + std::ptrdiff_t(i));
      t.from_uid = 0;
      t.many = nullptr;
      return t;
    }
    Tex t;
    if (use == Use::kCopy) {
      t = texture(w, h, view == DXGI_FORMAT_R32_FLOAT ? DXGI_FORMAT_R32_TYPELESS : view, view, D3D12_RESOURCE_FLAG_NONE,
                  nullptr, 1, scale);
    } else if (use == Use::kColor) {
      D3D12_CLEAR_VALUE cv{};
      cv.Format = view;
      t = texture(w, h, view, view, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, &cv, 1, scale);
      t.rtv = view_slot(rtv_heap_.Get(), rtv_count_, rtv_size_, free_rtvs_);
      device_->CreateRenderTargetView(t.res.Get(), nullptr, t.rtv);
    } else {
      D3D12_CLEAR_VALUE cv{};
      cv.Format = DXGI_FORMAT_D32_FLOAT;
      cv.DepthStencil.Depth = depth_start();
      t = texture(w, h, DXGI_FORMAT_R32_TYPELESS, view, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, &cv, 1, scale);
      t.depth = true;
      t.dsv = view_slot(dsv_heap_.Get(), dsv_count_, dsv_size_, free_dsvs_);
      D3D12_DEPTH_STENCIL_VIEW_DESC dd{};
      dd.Format = DXGI_FORMAT_D32_FLOAT;
      dd.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
      device_->CreateDepthStencilView(t.res.Get(), &dd, t.dsv);
    }
    t.pooled = true;
    return t;
  }
  Tex copy_texture(std::uint32_t w, std::uint32_t h, DXGI_FORMAT view, float scale) {
    return pooled(Use::kCopy, w, h, view, scale);
  }
  static D3D12_CPU_DESCRIPTOR_HANDLE view_slot(ID3D12DescriptorHeap* heap, UINT& count, UINT size,
                                               std::vector<D3D12_CPU_DESCRIPTOR_HANDLE>& free) {
    if (!free.empty()) {
      const D3D12_CPU_DESCRIPTOR_HANDLE h = free.back();
      free.pop_back();
      return h;
    }
    if (count >= kRtvs) {
      std::fprintf(stderr, "too many render targets\n");
      std::exit(1);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE h = heap->GetCPUDescriptorHandleForHeapStart();
    h.ptr += SIZE_T(count++) * size;
    return h;
  }
  // The depth the frame began with (the previous frame's resolve cleared to it).
  float depth_start() const { return float(cap_->regs0[RB_DEPTH_CLEAR] >> 8) / 16777215.0f; }
  void trim_pool() {
    for (std::size_t i = pool_.size(); i-- > 0;)
      if (pool_[i].first + 60 < frame_no_) {
        pool_[i].second.pooled = false;
        drop(pool_[i].second);
        pool_.erase(pool_.begin() + std::ptrdiff_t(i));
      }
  }
  void drop_subs(std::uint32_t base) {
    auto it = sub_textures_.find(base);
    if (it == sub_textures_.end()) return;
    for (auto& kv : it->second) drop(kv.second);
    sub_textures_.erase(it);
  }
  void set_resolved(std::uint32_t key, Tex t) {
    auto it = resolved_.find(key);
    if (it != resolved_.end()) drop(it->second);
    drop_subs(key);
    resolved_[key] = t;
  }

  // ---- Device -----------------------------------------------------------------------
  void init_device() {
    ComPtr<IDXGIFactory4> factory;
    HR(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)));
    if (!warp_) {
      ComPtr<IDXGIAdapter1> adapter;
      for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 desc;
        adapter->GetDesc1(&desc);
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
        if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)))) break;
      }
    }
    if (!device_) {
      ComPtr<IDXGIAdapter> adapter;
      HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
      HR(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)));
      std::fprintf(stderr, "[replay] device WARP (software)\n");
    }
    // For measuring: the GPU at one clock (needs Windows' developer mode).
    if (std::getenv("WOS_RENDER_STABLE")) device_->SetStablePowerState(TRUE);
    D3D12_COMMAND_QUEUE_DESC qd{};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    HR(device_->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue_)));
    for (Context& c : contexts_)
      HR(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&c.allocator)));
    HR(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, ctx().allocator.Get(), nullptr,
                                  IID_PPV_ARGS(&list_)));
    HR(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)));
    event_ = CreateEventA(nullptr, FALSE, FALSE, nullptr);
  }

  // Two frames can be under way: the one being recorded and the one the GPU
  // draws. Each has its own command memory, upload ring, part of the shader-
  // visible view heap and resources to free once the GPU is done with it.
  static constexpr std::uint32_t kContexts = 2;
  struct Context {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12Resource> upload;
    std::uint8_t* upload_map = nullptr;
    std::vector<ComPtr<ID3D12Resource>> retired;
    UINT64 fence = 0;     // reached when the GPU is done with it
    bool timed = false;  // its timestamps are written
  };
  Context& ctx() { return contexts_[context_]; }

  void wait_for(UINT64 value) {
    if (fence_->GetCompletedValue() >= value) return;
    const auto t0 = std::chrono::steady_clock::now();
    HR(fence_->SetEventOnCompletion(value, event_));
    WaitForSingleObject(event_, INFINITE);
    stats_.ms_gpu += ms_since(t0);
  }

  // Hands what is recorded to the GPU and records on, without waiting.
  void flush() {
    if (work_open_)  // a profile's count cannot go on in the next list
      list_->EndQuery(work_heap_.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, context_ * kMarks + UINT(marks_[context_].size()) - 1);
    work_open_ = false;
    HR(list_->Close());
    ID3D12CommandList* lists[] = {list_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    HR(queue_->Signal(fence_.Get(), ++fence_value_));
    ctx().fence = fence_value_;
    HR(list_->Reset(ctx().allocator.Get(), nullptr));
    bind_heaps_ = true;
  }

  // ---- GPU profile (WOS_RENDER_GPUPROF=1) --------------------------------------------------
  // A timestamp wherever the kind of work changes: a line per stretch of draws
  // into one target, resolve and clear, printed for every frame.
  static constexpr std::uint32_t kMarks = 4096;
  void mark(const std::string& label) {
    if (!gpu_prof_ || label == mark_label_) return;
    if (!mark_heap_) {
      D3D12_QUERY_HEAP_DESC qh{};
      qh.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
      qh.Count = kMarks * kContexts;
      HR(device_->CreateQueryHeap(&qh, IID_PPV_ARGS(&mark_heap_)));
      mark_data_ = buffer(kMarks * kContexts * 8, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
      qh.Type = D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS;
      HR(device_->CreateQueryHeap(&qh, IID_PPV_ARGS(&work_heap_)));
      work_data_ = buffer(kMarks * kContexts * sizeof(D3D12_QUERY_DATA_PIPELINE_STATISTICS), D3D12_HEAP_TYPE_READBACK,
                          D3D12_RESOURCE_STATE_COPY_DEST);
    }
    auto& m = marks_[context_];
    if (m.size() >= kMarks) return;
    mark_label_ = label;
    const UINT at = context_ * kMarks + UINT(m.size());
    if (work_open_) list_->EndQuery(work_heap_.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, at - 1);
    list_->EndQuery(mark_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, at);
    work_open_ = label != "end";
    if (work_open_) list_->BeginQuery(work_heap_.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, at);
    m.push_back(label);
  }
  void print_marks() {
    auto& m = marks_[context_];
    if (m.empty() || !gpu_hz_) return;
    std::uint8_t *p = nullptr, *q = nullptr;
    if (SUCCEEDED(mark_data_->Map(0, nullptr, reinterpret_cast<void**>(&p))) &&
        SUCCEEDED(work_data_->Map(0, nullptr, reinterpret_cast<void**>(&q)))) {
      const auto* w = reinterpret_cast<const D3D12_QUERY_DATA_PIPELINE_STATISTICS*>(q) + context_ * kMarks;
      const std::uint64_t* t = reinterpret_cast<const std::uint64_t*>(p) + context_ * kMarks;
      for (std::size_t i = 0; i + 1 < m.size(); ++i)
        std::fprintf(stderr, "[gpu] %8.3f ms  %s | %.0f K vertices, %.0f K triangles, %.0f K pixels\n",
                     double(t[i + 1] - t[i]) * 1000.0 / double(gpu_hz_), m[i].c_str(), double(w[i].VSInvocations) / 1000.0,
                     double(w[i].CPrimitives) / 1000.0, double(w[i].PSInvocations) / 1000.0);
      std::fprintf(stderr, "[gpu] %8.3f ms  whole frame\n", double(t[m.size() - 1] - t[0]) * 1000.0 / double(gpu_hz_));
      mark_data_->Unmap(0, nullptr);
      work_data_->Unmap(0, nullptr);
    }
    m.clear();
  }

  // Moves on to the other context, once the GPU has finished with it.
  void next_context() {
    flush();
    context_ = (context_ + 1) % kContexts;
    Context& c = ctx();
    wait_for(c.fence);
    if (gpu_prof_) print_marks();
    soft_judge();
    if (c.timed) {
      const D3D12_RANGE range{context_ * 16, context_ * 16 + 16};
      std::uint8_t* p = nullptr;
      if (SUCCEEDED(query_data_->Map(0, &range, reinterpret_cast<void**>(&p)))) {
        std::uint64_t t[2];
        std::memcpy(t, p + context_ * 16, 16);
        query_data_->Unmap(0, nullptr);
        if (t[1] > t[0] && gpu_hz_) stats_.ms_gpu_busy = double(t[1] - t[0]) * 1000.0 / double(gpu_hz_);
      }
      c.timed = false;
    }
    HR(list_->Close());
    HR(c.allocator->Reset());
    HR(list_->Reset(c.allocator.Get(), nullptr));
    c.retired.clear();
    upload_at_ = 0;
  }

  void wait_idle() {
    flush();
    wait_for(fence_value_);
  }

  // Runs what is recorded and waits for it; the upload ring starts over.
  void submit() {
    soft_count_end();  // a query cannot stay open over a list's end
    wait_idle();
    HR(list_->Close());
    HR(ctx().allocator->Reset());
    HR(list_->Reset(ctx().allocator.Get(), nullptr));
    upload_at_ = 0;
    ctx().retired.clear();
    vs_const_at_ = ps_const_at_ = state_at_ = 0;  // they were in the ring
  }

  ComPtr<ID3D12Resource> buffer(std::uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = heap;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = size;
    rd.Height = rd.DepthOrArraySize = rd.MipLevels = 1;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> b;
    HR(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, state, nullptr, IID_PPV_ARGS(&b)));
    return b;
  }

  // Upload ring: constants, indices and texture data for the commands being recorded.
  D3D12_GPU_VIRTUAL_ADDRESS upload(const void* data, std::size_t size, std::size_t align, void** where = nullptr) {
    std::uint64_t at = (upload_at_ + align - 1) & ~std::uint64_t(align - 1);
    if (at + size > kUploadSize) {
      submit();
      at = 0;
    }
    if (data) std::memcpy(ctx().upload_map + at, data, size);
    if (where) *where = ctx().upload_map + at;
    upload_at_ = at + size;
    return ctx().upload->GetGPUVirtualAddress() + at;
  }

  void transition(Tex& t, D3D12_RESOURCE_STATES to) {
    if (t.state == to) return;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = t.res.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = t.state;
    b.Transition.StateAfter = to;
    list_->ResourceBarrier(1, &b);
    t.state = to;
  }

  Tex texture(std::uint32_t w, std::uint32_t h, DXGI_FORMAT resource_format, DXGI_FORMAT view_format,
              D3D12_RESOURCE_FLAGS flags, const D3D12_CLEAR_VALUE* clear = nullptr, std::uint32_t mips = 1,
              float scale = 1.0f, UINT samples = 1) {
    Tex t;
    t.width = w;
    t.height = h;
    t.scale = scale;
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = t.px(w);
    rd.Height = t.px(h);
    rd.DepthOrArraySize = 1;
    rd.MipLevels = UINT16(mips);
    rd.Format = resource_format;
    rd.SampleDesc.Count = samples;
    rd.Flags = flags;
    t.format = view_format;
    t.state = D3D12_RESOURCE_STATE_COMMON;
    t.uid = ++next_uid_;
    HR(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, t.state, clear, IID_PPV_ARGS(&t.res)));
    D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = view_format;
    sd.ViewDimension = samples > 1 ? D3D12_SRV_DIMENSION_TEXTURE2DMS : D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    if (samples == 1) sd.Texture2D.MipLevels = mips;
    if (!free_slots_.empty()) {
      t.slot = int(free_slots_.back());
      free_slots_.pop_back();
    } else {
      t.slot = int(srv_count_++);
    }
    t.srv = cpu_srv(std::uint32_t(t.slot));
    device_->CreateShaderResourceView(t.res.Get(), &sd, t.srv);
    return t;
  }

  D3D12_CPU_DESCRIPTOR_HANDLE cpu_srv(std::uint32_t i) {
    if (i >= kCpuSrvs) {
      std::fprintf(stderr, "too many textures\n");
      std::exit(1);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE h = cpu_srv_heap_->GetCPUDescriptorHandleForHeapStart();
    h.ptr += SIZE_T(i) * srv_size_;
    return h;
  }

  // ---- Fixed objects ----------------------------------------------------------------------
  void setup() {
    srv_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    sampler_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    rtv_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    dsv_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    auto heap = [&](D3D12_DESCRIPTOR_HEAP_TYPE type, UINT n, bool visible, ComPtr<ID3D12DescriptorHeap>& out) {
      D3D12_DESCRIPTOR_HEAP_DESC hd{};
      hd.Type = type;
      hd.NumDescriptors = n;
      hd.Flags = visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
      HR(device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&out)));
    };
    heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kCpuSrvs, false, cpu_srv_heap_);
    heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kGpuSrvs, true, gpu_srv_heap_);
    heap(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, kCpuSamplers, false, cpu_sampler_heap_);
    heap(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, kGpuSamplers, true, gpu_sampler_heap_);
    heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kRtvs, false, rtv_heap_);
    heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, kRtvs, false, dsv_heap_);

    // Null views for the 1D, 3D and cube tables (no such textures yet) and a grey 2D texture.
    for (int dim = 0; dim < 3; ++dim) {
      D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
      sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
      sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
      if (dim == 0) {
        sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE1D;
        sd.Texture1D.MipLevels = 1;
      } else if (dim == 1) {
        sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
        sd.Texture3D.MipLevels = 1;
      } else {
        sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
        sd.TextureCube.MipLevels = 1;
      }
      null_srv_[dim] = cpu_srv(srv_count_++);
      device_->CreateShaderResourceView(nullptr, &sd, null_srv_[dim]);
    }
    for (Context& c : contexts_) {
      c.upload = buffer(kUploadSize, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
      HR(c.upload->Map(0, nullptr, reinterpret_cast<void**>(&c.upload_map)));
    }
    D3D12_QUERY_HEAP_DESC qh{};
    qh.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    qh.Count = kContexts * 2;
    HR(device_->CreateQueryHeap(&qh, IID_PPV_ARGS(&queries_)));
    query_data_ = buffer(kContexts * 16, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    if (FAILED(queue_->GetTimestampFrequency(&gpu_hz_))) gpu_hz_ = 0;
    {
      const std::uint32_t grey = 0xFF808080u;
      std::vector<std::uint32_t> px(1, grey);
      dummy2d_ = upload_rgba8(px, 1, 1);
      if (const char* file = std::getenv("WOS_TEXTURES"); file && *file) {
        const char* mb = std::getenv("WOS_TEXTURES_MB");
        if (pack_.open(device_.Get(), texture_file_open ? texture_file_open(file) : std::fopen(file, "rb"),
                       std::uint64_t(mb ? std::max(16, std::atoi(mb)) : 1024) << 20))
          std::fprintf(stderr, "[textures] %zu better ones in %s\n", pack_.size(), file);
      }
    }

    // Guest memory: one 512 MB buffer the vertex shaders read (vertex pulling),
    // filled by the blocks each frame records.
    shared_ = buffer(kMemorySize, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST);
    barrier(shared_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kSharedState);

    // Root signature: the binding model of wos_xenos_common.hlsli.
    D3D12_DESCRIPTOR_RANGE srv_ranges[4]{};
    for (UINT i = 0; i < 4; ++i) {
      srv_ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
      srv_ranges[i].NumDescriptors = 32;
      srv_ranges[i].BaseShaderRegister = 1;
      srv_ranges[i].RegisterSpace = i + 1;  // 1D, 2D, 3D, cube
      srv_ranges[i].OffsetInDescriptorsFromTableStart = i * 32;
    }
    D3D12_DESCRIPTOR_RANGE sampler_range{};
    sampler_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
    sampler_range.NumDescriptors = 32;
    D3D12_ROOT_PARAMETER p[6]{};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;  // b0, vertex stage constants
    p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;  // b0, pixel stage constants
    p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;  // b1, WosState
    p[2].Descriptor.ShaderRegister = 1;
    p[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;  // t0, guest memory
    p[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    p[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[4].DescriptorTable.NumDescriptorRanges = 4;
    p[4].DescriptorTable.pDescriptorRanges = srv_ranges;
    p[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    p[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[5].DescriptorTable.NumDescriptorRanges = 1;
    p[5].DescriptorTable.pDescriptorRanges = &sampler_range;
    p[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC rsd{};
    rsd.NumParameters = 6;
    rsd.pParameters = p;
    ComPtr<ID3DBlob> blob, error;
    const HRESULT hr = D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error);
    if (FAILED(hr) && error) std::fprintf(stderr, "%s\n", static_cast<const char*>(error->GetBufferPointer()));
    HR(hr);
    HR(device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root_)));
    rect_gs_ = src_.rectlist_gs();
  }

  // ---- Render targets ---------------------------------------------------------------------
  // The console's EDRAM cannot hold a 1280x720 picture with two samples, so the
  // game draws the whole scene once per band of rows and resolves each band.
  // Here a target has all the rows: when the bands' draws are the same, the
  // first is drawn with the scissor of all of them and the others are skipped.
  struct Band {
    bool skip = false;
    std::uint32_t bottom = 0;  // not 0: draw down to this row
  };
  using TargetKey = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>;
  std::vector<TargetKey> plan_keys_;
  struct BandDraw {  // what has to match between bands
    std::uint32_t initiator, index_base, index_size, vs, ps, mode, surface, color, depth, yscale, yoffset, br;
    bool same(const BandDraw& o) const {
      return initiator == o.initiator && index_base == o.index_base && index_size == o.index_size && vs == o.vs &&
             ps == o.ps && mode == o.mode && surface == o.surface && color == o.color && depth == o.depth &&
             ((initiator & 0x3Fu) == 1u || (yscale == o.yscale && yoffset == o.yoffset));  // points are not drawn
    }
  };
  struct BandEnd {  // a colour resolve
    std::size_t at;
    std::uint32_t surface, size, x0, x1, y0, y1;
  };

  void plan_bands(const std::vector<BandDraw>& draws, const std::vector<BandEnd>& ends) {
    bands_.assign(draws.size(), Band{});
    if (diag_ == 6 && frame_no_ % 20 == 0) {  // the colour resolves, to see why bands do not merge
      for (const BandEnd& e : ends)
        std::fprintf(stderr, "[bands] frame %u draw %zu of %zu: surface %08X size %08X x %u-%u y %u-%u\n", frame_no_, e.at,
                     draws.size(), e.surface, e.size, e.x0, e.x1, e.y0, e.y1);
    }
    for (std::size_t first = 0; first < ends.size();) {
      std::size_t last = first;
      const BandEnd& f = ends[first];
      while (f.y0 == 0 && last + 1 < ends.size()) {
        const BandEnd &a = ends[last], &b = ends[last + 1];
        if (b.surface != a.surface || b.size != a.size || b.x0 != a.x0 || b.x1 != a.x1 || b.y0 != a.y1 || b.y1 <= b.y0)
          break;
        const std::size_t n = b.at - a.at;  // draws of band b, with its resolve
        if (n > f.at + 1 || (first && n > f.at - ends[first - 1].at)) {
          if (gpu_prof_ || diag_ == 6) std::fprintf(stderr, "[bands] %zu draws in a band, more than the first's\n", n);
          break;
        }
        bool same = true;
        std::size_t i = 0;
        for (; i < n && same; ++i) same = draws[b.at - i].same(draws[f.at - i]);
        if (!same) {
          if (gpu_prof_ || diag_ == 6) {
            const BandDraw &p = draws[b.at - (i - 1)], &q = draws[f.at - (i - 1)];
            std::fprintf(stderr, "[bands] draw %zu of %zu from the end differs: %08X/%08X ib %08X/%08X %08X/%08X vs %u/%u ps %u/%u "
                         "mode %u/%u surf %08X/%08X col %08X/%08X z %08X/%08X vp %08X/%08X %08X/%08X\n", i - 1, n,
                         p.initiator, q.initiator, p.index_base, q.index_base, p.index_size, q.index_size, p.vs, q.vs, p.ps, q.ps,
                         p.mode, q.mode, p.surface, q.surface, p.color, q.color, p.depth, q.depth, p.yscale, q.yscale, p.yoffset,
                         q.yoffset);
          }
          break;
        }
        ++last;
      }
      if (last > first) {
        const std::size_t begin = first ? ends[first - 1].at + 1 : 0;
        for (std::size_t i = begin; i <= f.at; ++i)
          if (draws[i].surface == f.surface && ((draws[i].br >> 16) & 0x7FFFu) == f.y1) bands_[i].bottom = ends[last].y1;
        for (std::size_t i = f.at + 1; i <= ends[last].at; ++i) bands_[i].skip = true;
      }
      first = last + 1;
    }
  }

  void plan_heights() {
    std::vector<std::uint32_t> r = cap_->regs0;
    std::vector<BandDraw> draws;
    std::vector<BandEnd> ends;
    draws.reserve(cap_->draws.size());
    std::vector<std::pair<TargetKey, std::size_t>> uses;
    for (const Draw& d : cap_->draws) {
      for (const auto& c : d.changes)
        if (c.first < r.size()) r[c.first] = c.second;
      const std::uint32_t tl = r[PA_SC_WINDOW_SCISSOR_TL], br = r[PA_SC_WINDOW_SCISSOR_BR];
      const bool copy = (r[RB_MODECONTROL] & 7u) == 6u;
      draws.push_back({d.initiator, d.index_base, d.index_size, d.vs, d.ps, r[RB_MODECONTROL] & 7u, r[RB_SURFACE_INFO],
                       r[RB_COLOR_INFO], r[RB_DEPTH_INFO], r[PA_CL_VPORT_XSCALE + 2], r[PA_CL_VPORT_XSCALE + 3], br});
      if (copy && (r[RB_COPY_CONTROL] & 7u) < 4u && ((r[RB_COPY_CONTROL] >> 20) & 3u) != 3u)
        ends.push_back({draws.size() - 1, r[RB_SURFACE_INFO], r[RB_COPY_DEST_PITCH], tl & 0x7FFFu, br & 0x7FFFu,
                        (tl >> 16) & 0x7FFFu, (br >> 16) & 0x7FFFu});
      const std::uint32_t pitch = target_pitch(r[RB_SURFACE_INFO]);
      if (!pitch || quick_clear_surface(r, d.initiator)) continue;
      const std::uint32_t source = copy ? r[RB_COPY_CONTROL] & 7u : 0u;
      std::vector<TargetKey>& now = plan_keys_;
      now.clear();
      if (source < 4) now.push_back(color_key(source ? r[RB_COLOR1_INFO + source - 1] : r[RB_COLOR_INFO], pitch));
      if (copy ? source == 4 : (r[RB_DEPTHCONTROL] & 2u) != 0) now.push_back(depth_key(r[RB_DEPTH_INFO], pitch));
      if (!copy && (d.initiator & 0x3Fu) == 1u) now.clear();  // points are not drawn
      // How far right the draw or resolve reaches; 0: it does not say (screen
      // rectangles, such as clears), and what is resolved counts.
      std::uint32_t right = 0;
      if (copy) {
        right = std::min(br & 0x7FFFu, r[RB_COPY_DEST_PITCH] & 0x3FFFu);
      } else if ((r[PA_CL_VTE_CNTL] & 3u) == 3u) {
        const float xs = std::fabs(as_float(r[PA_CL_VPORT_XSCALE])), xo = as_float(r[PA_CL_VPORT_XSCALE + 1]);
        if (std::isfinite(xs) && std::isfinite(xo) && xs + xo >= 1.0f && xs + xo <= float(pitch & 0x3FFFu))
          right = std::uint32_t(std::ceil(xs + xo));
      }
      for (const TargetKey& k : now) {
        uses.push_back({k, draws.size() - 1});
        if (!right) continue;
        auto& w = planned_width_[k];
        w = std::max(w, right);
      }
      if (!copy && right && !(r[RB_DEPTHCONTROL] & 2u)) {  // bound, though not tested
        auto& w = planned_width_[depth_key(r[RB_DEPTH_INFO], pitch)];
        w = std::max(w, right);
      }
      std::uint32_t bottom = (r[PA_SC_WINDOW_SCISSOR_BR] >> 16) & 0x7FFFu;
      const std::uint32_t screen = (r[PA_SC_SCREEN_SCISSOR_BR] >> 16) & 0x7FFFu;
      if (screen) bottom = std::min(bottom, screen);
      // The game leaves the scissor at 2048 rows for most targets: where a
      // draw has a viewport, or a resolve a rectangle, that is what counts.
      bool exact = copy && bottom < 2048u;
      if (!copy && (r[PA_CL_VTE_CNTL] & 12u) == 12u) {
        const float ys = std::fabs(as_float(r[PA_CL_VPORT_XSCALE + 2])), yo = as_float(r[PA_CL_VPORT_XSCALE + 3]);
        if (std::isfinite(ys) && std::isfinite(yo) && ys + yo >= 1.0f && ys + yo <= 2048.0f) {
          bottom = std::uint32_t(std::ceil(ys + yo));
          exact = true;
        }
      }
      auto& plan = exact ? planned_ : planned_loose_;
      bottom = std::clamp(bottom, 16u, 2048u);
      for (std::uint32_t info : {r[RB_COLOR_INFO], r[RB_COLOR1_INFO], r[RB_COLOR1_INFO + 1], r[RB_COLOR1_INFO + 2]}) {
        auto& h = plan[std::make_tuple(0u, info & 0xFFFu, pitch, edram_format((info >> 16) & 0xFu))];
        h = std::max(h, bottom);
      }
      auto& hz = plan[std::make_tuple(1u, r[RB_DEPTH_INFO] & 0xFFFu, pitch, 0u)];
      hz = std::max(hz, bottom);
    }
    if (diag_ != 4) plan_bands(draws, ends);
    else bands_.clear();
    for (const auto& u : uses)
      if (u.second >= bands_.size() || !bands_[u.second].skip) last_use_[u.first] = u.second;
  }

  std::uint32_t planned(const TargetKey& key, std::uint32_t fallback) const {
    auto it = planned_.find(key);
    if (it != planned_.end()) return (it->second + 15u) & ~15u;
    it = planned_loose_.find(key);
    return it != planned_loose_.end() ? std::max(it->second, fallback) : fallback;
  }

  // As wide as what is drawn and resolved, not as the row length in EDRAM (a
  // multiple of 80): a resolve of all of it can then take the texture itself.
  std::uint32_t planned_width(const TargetKey& key) const {
    auto it = planned_width_.find(key);
    const std::uint32_t pitch = std::get<2>(key) & 0x3FFFu;
    return it != planned_width_.end() ? std::min(it->second, pitch) : pitch;
  }

  // The picture's own targets are drawn larger (set_scale); shadow maps, the
  // glow's and other small ones keep the game's size.
  float pitch_scale(std::uint32_t pitch) const { return (pitch & 0x3FFFu) == 1280u ? scale_ : 1.0f; }
  // The game clears depth buffers four times as fast by drawing a rectangle of screen
  // coordinates as if the surface had half the pixels each way and four samples in
  // each: the same EDRAM. For such a draw this is the real surface, otherwise 0.
  static std::uint32_t quick_clear_surface(const std::vector<std::uint32_t>& r, std::uint32_t initiator) {
    const std::uint32_t info = r[RB_SURFACE_INFO];
    return (r[RB_MODECONTROL] & 7u) == 5u && (initiator & 0x3Fu) == 8u && ((info >> 16) & 3u) == 2u &&
                   !(r[PA_CL_VTE_CNTL] & 15u) && (info & 0x3FFFu) < 0x1000u
               ? (info & 0x3FFFu) * 2u
               : 0u;
  }
  // The row length of the targets, as in RB_SURFACE_INFO, and above it the samples per
  // pixel to draw with where the game uses several (WOS_RENDER_AA): the picture's
  // targets only. The same EDRAM with and without them is two targets.
  std::uint32_t target_pitch(std::uint32_t surface_info) const {
    const std::uint32_t pitch = surface_info & 0x3FFFu;
    return aa_ > 1 && pitch == 1280u && ((surface_info >> 16) & 3u) ? pitch | aa_ << 16 : pitch;
  }

  Tex& target(const TargetKey& key, Use use, DXGI_FORMAT f, std::uint32_t height) {
    auto it = targets_.find(key);
    height = planned(key, height);
    const std::uint32_t width = planned_width(key);
    if (it != targets_.end()) {
      if (it->second.height >= height && it->second.width == width) return it->second;
      height = std::max(height, it->second.height);
      drop(it->second);  // larger than any frame before: a new texture
      targets_.erase(it);
    }
    Tex& out = targets_[key] = pooled(use, width, height, f, pitch_scale(std::get<2>(key)));
    if (const UINT samples = std::get<2>(key) >> 16) out.many = &many_samples(key, out, samples);
    clear_target(out);
    return out;
  }
  // The texture with several samples per pixel that a target is drawn into.
  Tex& many_samples(const TargetKey& key, const Tex& one, UINT samples) {
    Tex& t = many_[key];
    if (t.res && t.width == one.width && t.height == one.height) return t;
    if (t.res) drop(t);
    D3D12_CLEAR_VALUE cv{};
    if (one.depth) {
      cv.Format = DXGI_FORMAT_D32_FLOAT;
      cv.DepthStencil.Depth = depth_start();
      t = texture(one.width, one.height, DXGI_FORMAT_R32_TYPELESS, one.format, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,
                  &cv, 1, one.scale, samples);
      t.depth = true;
      t.dsv = view_slot(dsv_heap_.Get(), dsv_count_, dsv_size_, free_dsvs_);
      D3D12_DEPTH_STENCIL_VIEW_DESC dd{};
      dd.Format = DXGI_FORMAT_D32_FLOAT;
      dd.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DMS;
      device_->CreateDepthStencilView(t.res.Get(), &dd, t.dsv);
    } else {
      cv.Format = one.format;
      t = texture(one.width, one.height, one.format, one.format, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, &cv, 1,
                  one.scale, samples);
      t.rtv = view_slot(rtv_heap_.Get(), rtv_count_, rtv_size_, free_rtvs_);
      device_->CreateRenderTargetView(t.res.Get(), nullptr, t.rtv);
    }
    return t;
  }
  // What a target is drawn into.
  static Tex& drawn(Tex& t) { return t.many ? *t.many : t; }
  // Brings a target's own texture up to date with its samples, before it is read:
  // their average for colours, the first one for depth.
  void flatten(Tex& t) {
    if (!t.many || t.flat_writes == t.writes) return;
    t.flat_writes = t.writes;
    Tex& m = *t.many;
    if (!t.depth) {
      transition(m, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
      transition(t, D3D12_RESOURCE_STATE_RESOLVE_DEST);
      list_->ResolveSubresource(t.res.Get(), 0, m.res.Get(), 0, t.format);
      return;
    }
    if (!present_root_) init_present();
    if (!flatten_pso_) {
      ComPtr<ID3DBlob> ps, errors;
      HR(D3DCompile(kFlattenHlsl, std::strlen(kFlattenHlsl), "flatten", nullptr, nullptr, "ps", "ps_5_0",
                    D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &ps, &errors));
      D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
      pd.pRootSignature = present_root_.Get();
      pd.VS = {present_vs_->GetBufferPointer(), present_vs_->GetBufferSize()};
      pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
      pd.SampleMask = UINT_MAX;
      pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
      pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
      pd.DepthStencilState.DepthEnable = TRUE;
      pd.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
      pd.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
      pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
      pd.DSVFormat = DXGI_FORMAT_D32_FLOAT;
      pd.SampleDesc.Count = 1;
      HR(device_->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&flatten_pso_)));
    }
    if (gpu_srv_count_ + 2 > (context_ + 1) * (kGpuSrvs / kContexts)) {  // one more for present()
      std::fprintf(stderr, "descriptor heap full\n");
      std::exit(1);
    }
    transition(m, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    transition(t, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = gpu_srv_heap_->GetCPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = gpu_srv_heap_->GetGPUDescriptorHandleForHeapStart();
    cpu.ptr += SIZE_T(gpu_srv_count_) * srv_size_;
    gpu.ptr += UINT64(gpu_srv_count_) * srv_size_;
    ++gpu_srv_count_;
    device_->CopyDescriptorsSimple(1, cpu, m.srv, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    ID3D12DescriptorHeap* heaps[] = {gpu_srv_heap_.Get()};
    list_->SetDescriptorHeaps(1, heaps);
    bind_heaps_ = true;  // the next draw sets everything again
    list_->OMSetRenderTargets(0, nullptr, FALSE, &t.dsv);
    list_->SetGraphicsRootSignature(present_root_.Get());
    list_->SetPipelineState(flatten_pso_.Get());
    list_->SetGraphicsRootDescriptorTable(1, gpu);
    list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const D3D12_VIEWPORT v{0, 0, float(t.px(t.width)), float(t.px(t.height)), 0.0f, 1.0f};
    list_->RSSetViewports(1, &v);
    const D3D12_RECT sc{0, 0, LONG(t.px(t.width)), LONG(t.px(t.height))};
    list_->RSSetScissorRects(1, &sc);
    list_->DrawInstanced(3, 1, 0, 0);
  }
  // ---- Smoke at half the resolution --------------------------------------------------------
  // Smoke and dust are many large, blurred, transparent pictures one over the
  // other: in fights they covered the screen up to ten times and took half of the
  // GPU's time. When there is that much, a run of such draws goes to a target of
  // half the size, which then goes over the picture once. That costs about a screen
  // of its own, so each run is judged by the samples that the same run (by its order in
  // the frame) had the last time they were counted.
  static constexpr std::uint32_t kSoftRuns = 64;
  bool soft_can(const std::vector<std::uint32_t>& r, const Tex* color, const Tex* depth, float grow, std::uint32_t mask,
                bool triangles) const {
    if (!soft_mode_ || !color || !depth || !triangles || grow != 1.0f || color->many || depth->many) return false;
    if (color->format != DXGI_FORMAT_R16G16B16A16_FLOAT || color->width < 640 || (mask & 7u) != 7u) return false;
    if (color->width != depth->width || color->height != depth->height || color->scale != depth->scale) return false;
    if ((r[RB_DEPTHCONTROL] & 0x77u) != 0x62u) return false;  // tested (nearer or same), not written, no stencil
    const std::uint32_t b = r[RB_BLENDCONTROL0], from = b & 0x1Fu, op = (b >> 5) & 7u, to = (b >> 8) & 0x1Fu;
    return (from == 1u || from == 6u) && op == 0u && (to == 1u || to == 7u);  // (one | alpha), (one | 1 - alpha)
  }
  // The blend of such a draw into the small target: colours as the game has them,
  // and in alpha how much of the picture behind is covered.
  static std::uint32_t soft_blend(std::uint32_t b) {
    const bool adds = ((b >> 8) & 0x1Fu) == 1u;
    return (b & 0xFFFFu) | (adds ? 0u : 1u) << 16 | (adds ? 1u : 7u) << 24;
  }
  void soft_begin(Tex& color, Tex& depth) {
    soft_color_of_ = color.uid;
    soft_depth_of_ = depth.uid;
    soft_run_ = true;
    auto& n = soft_runs_[context_];
    if (n < kSoftRuns) {
      if (!soft_queries_) {
        D3D12_QUERY_HEAP_DESC qh{};
        qh.Type = D3D12_QUERY_HEAP_TYPE_OCCLUSION;
        qh.Count = kSoftRuns * kContexts;
        HR(device_->CreateQueryHeap(&qh, IID_PPV_ARGS(&soft_queries_)));
        soft_data_ = buffer(kSoftRuns * kContexts * 8, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
      }
      list_->BeginQuery(soft_queries_.Get(), D3D12_QUERY_TYPE_OCCLUSION, context_ * kSoftRuns + n);
      soft_counting_ = true;
    }
    soft_small_ = soft_mode_ == 1 || (soft_counting_ && soft_on_[n]);
    if (soft_counting_) soft_was_small_[context_][n] = soft_small_;
    if (!soft_small_) return;
    mark("smoke: depth at half size");
    if (!soft_root_) init_soft();
    const float scale = color.scale * 0.5f;
    if (soft_color_.width != color.width || soft_color_.height != color.height || soft_color_.scale != scale) {
      if (soft_color_.res) drop(soft_color_), drop(soft_depth_);
      soft_color_ = pooled(Use::kColor, color.width, color.height, color.format, scale);
      soft_depth_ = pooled(Use::kDepth, color.width, color.height, DXGI_FORMAT_R32_FLOAT, scale);
      soft_color_.pooled = soft_depth_.pooled = false;
    }
    soft_pass(depth, nullptr, soft_depth_);
    clear_target(soft_color_);
  }
  void soft_count_end() {
    if (!soft_counting_) return;
    list_->EndQuery(soft_queries_.Get(), D3D12_QUERY_TYPE_OCCLUSION, context_ * kSoftRuns + soft_runs_[context_]);
    soft_counting_ = false;
    ++soft_runs_[context_];
  }
  void soft_end() {
    if (!soft_run_) return;
    soft_run_ = false;
    soft_count_end();
    if (!soft_small_) return;
    soft_small_ = false;
    mark("smoke: over the picture");
    Tex *color = nullptr, *depth = nullptr;
    for (auto& kv : targets_) {
      if (kv.second.uid == soft_color_of_) color = &kv.second;
      if (kv.second.uid == soft_depth_of_) depth = &kv.second;
    }
    if (color && depth) {
      soft_pass(*depth, color, soft_depth_);
      ++color->writes;
    }
  }
  // picture: the smoke goes over it; without one, `reduced` gets the depth at half size.
  void soft_pass(Tex& depth, Tex* picture, Tex& reduced) {
    const auto kRead = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    if (gpu_srv_count_ + 4 > (context_ + 1) * (kGpuSrvs / kContexts)) return;
    transition(depth, kRead);
    if (picture) {
      transition(soft_color_, kRead);
      transition(reduced, kRead);
      transition(*picture, D3D12_RESOURCE_STATE_RENDER_TARGET);
    } else {
      transition(reduced, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = gpu_srv_heap_->GetCPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = gpu_srv_heap_->GetGPUDescriptorHandleForHeapStart();
    cpu.ptr += SIZE_T(gpu_srv_count_) * srv_size_;
    gpu.ptr += UINT64(gpu_srv_count_) * srv_size_;
    gpu_srv_count_ += 3;
    const D3D12_CPU_DESCRIPTOR_HANDLE from[3] = {depth.srv, picture ? soft_color_.srv : depth.srv,
                                                 picture ? reduced.srv : depth.srv};
    for (int i = 0; i < 3; ++i, cpu.ptr += srv_size_)
      device_->CopyDescriptorsSimple(1, cpu, from[i], D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    ID3D12DescriptorHeap* heaps[] = {gpu_srv_heap_.Get()};
    list_->SetDescriptorHeaps(1, heaps);
    bind_heaps_ = true;  // the next draw sets everything again
    if (picture) list_->OMSetRenderTargets(1, &picture->rtv, FALSE, nullptr);
    else list_->OMSetRenderTargets(0, nullptr, FALSE, &reduced.dsv);
    list_->SetGraphicsRootSignature(soft_root_.Get());
    list_->SetPipelineState(picture ? soft_up_.Get() : soft_down_.Get());
    list_->SetGraphicsRootDescriptorTable(0, gpu);
    list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const Tex& to = picture ? *picture : reduced;
    const D3D12_VIEWPORT v{0, 0, float(to.px(to.width)), float(to.px(to.height)), 0.0f, 1.0f};
    list_->RSSetViewports(1, &v);
    const D3D12_RECT sc{0, 0, LONG(to.px(to.width)), LONG(to.px(to.height))};
    list_->RSSetScissorRects(1, &sc);
    list_->DrawInstanced(3, 1, 0, 0);
  }
  void init_soft() {
    if (!present_root_) init_present();
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 3;
    D3D12_ROOT_PARAMETER p{};
    p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p.DescriptorTable.NumDescriptorRanges = 1;
    p.DescriptorTable.pDescriptorRanges = &range;
    p.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rsd{};
    rsd.NumParameters = 1;
    rsd.pParameters = &p;
    ComPtr<ID3DBlob> blob, error;
    HR(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error));
    HR(device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&soft_root_)));
    for (const bool up : {false, true}) {
      ComPtr<ID3DBlob> ps, errors;
      const HRESULT hr = D3DCompile(kSoftHlsl, std::strlen(kSoftHlsl), "soft", nullptr, nullptr, up ? "up" : "down",
                                    "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &ps, &errors);
      if (FAILED(hr) && errors) std::fprintf(stderr, "%s\n", static_cast<const char*>(errors->GetBufferPointer()));
      HR(hr);
      D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
      pd.pRootSignature = soft_root_.Get();
      pd.VS = {present_vs_->GetBufferPointer(), present_vs_->GetBufferSize()};
      pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
      pd.SampleMask = UINT_MAX;
      pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
      pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
      pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
      pd.SampleDesc.Count = 1;
      if (up) {
        auto& b = pd.BlendState.RenderTarget[0];
        b.BlendEnable = TRUE;
        b.SrcBlend = b.SrcBlendAlpha = D3D12_BLEND_ONE;
        b.DestBlend = b.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        b.RenderTargetWriteMask = 7;
        pd.NumRenderTargets = 1;
        pd.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
      } else {
        pd.DepthStencilState.DepthEnable = TRUE;
        pd.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        pd.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        pd.DSVFormat = DXGI_FORMAT_D32_FLOAT;
      }
      HR(device_->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(up ? &soft_up_ : &soft_down_)));
    }
  }
  // ---- Our own light -----------------------------------------------------------------------
  // The game's own depth copy, for its soft smoke, comes when everything solid is drawn and
  // nothing transparent yet: there the picture gets its shade. Once a frame.
  void light_scene(const std::vector<std::uint32_t>& r) {
    if (light_[1] <= 0 || light_done_ || (r[RB_COPY_CONTROL] & 7u) != 4u || !scene_uid_) return;
    const std::uint32_t pitch = target_pitch(r[RB_SURFACE_INFO]);
    auto z = targets_.find(depth_key(r[RB_DEPTH_INFO], pitch));
    if ((pitch & 0x3FFFu) != 1280u || z == targets_.end()) return;
    Tex *depth = &z->second, *color = nullptr;
    for (auto& kv : targets_)
      if (kv.second.uid == scene_uid_) color = &kv.second;
    if (!color || color->width != depth->width || color->height != depth->height) return;
    light_done_ = true;
    flatten(*depth);
    // It is soft, so more pixels in the picture do not need more in it.
    const float scale = std::min(color->scale * 0.5f, 0.75f);
    for (Tex& t : shade_)
      if (t.width != color->width || t.height != color->height || t.scale != scale) {
        if (t.res) drop(t);
        t = pooled(Use::kColor, color->width, color->height,
                   &t == &shade_[2] ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R16G16_FLOAT, scale);
        t.pooled = false;
      }
    mark("light: distance");
    light_pass(4, *depth, *depth, *depth, shade_[2]);
    mark("light: shade");
    light_pass(0, shade_[2], shade_[2], shade_[2], shade_[0]);
    mark("light: blur");
    light_pass(1, *depth, shade_[0], *depth, shade_[1]);
    mark("light: over the picture");
    light_pass(2, *depth, shade_[1], *depth, *color);
  }
  // The finished picture, before the panel goes over it.
  void light_grade() {
    Tex* t = nullptr;
    for (auto& kv : targets_)
      if (kv.second.uid == grade_uid_) t = &kv.second;
    grade_uid_ = 0;
    if (!t) return;
    mark("light: colours");
    flatten(*t);
    if (graded_.width != t->width || graded_.height != t->height || graded_.scale != t->scale) {
      if (graded_.res) drop(graded_);
      graded_ = pooled(Use::kColor, t->width, t->height, t->format, t->scale);
      graded_.pooled = false;
    }
    transition(*t, D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(graded_, D3D12_RESOURCE_STATE_COPY_DEST);
    list_->CopyResource(graded_.res.Get(), t->res.Get());
    light_pass(3, graded_, graded_, graded_, *t);
  }
  void light_pass(int which, Tex& t0, Tex& t1, Tex& t2, Tex& target) {
    if (gpu_srv_count_ + 4 > (context_ + 1) * (kGpuSrvs / kContexts)) return;
    if (!light_root_) init_light();
    Tex& to = drawn(target);
    ID3D12PipelineState* pso = light_pipeline(which, target.format, target.many ? aa_ : 1u);
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = gpu_srv_heap_->GetCPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = gpu_srv_heap_->GetGPUDescriptorHandleForHeapStart();
    cpu.ptr += SIZE_T(gpu_srv_count_) * srv_size_;
    gpu.ptr += UINT64(gpu_srv_count_) * srv_size_;
    gpu_srv_count_ += 3;
    for (Tex* t : {&t0, &t1, &t2}) {
      transition(*t, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
      device_->CopyDescriptorsSimple(1, cpu, t->srv, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
      cpu.ptr += srv_size_;
    }
    transition(to, D3D12_RESOURCE_STATE_RENDER_TARGET);
    ++target.writes;
    ID3D12DescriptorHeap* heaps[] = {gpu_srv_heap_.Get()};
    list_->SetDescriptorHeaps(1, heaps);
    bind_heaps_ = true;  // the next draw sets everything again
    list_->OMSetRenderTargets(1, &to.rtv, FALSE, nullptr);
    list_->SetGraphicsRootSignature(light_root_.Get());
    list_->SetPipelineState(pso);
    const float W = float(to.px(to.width)), H = float(to.px(to.height));
    const float c[12] = {W, H, light_[6], light_[6] * 0.5625f, light_[0], light_[1], light_[2], light_[3], light_[4], light_[5], light_[7], light_[8]};
    list_->SetGraphicsRoot32BitConstants(0, 12, c, 0);
    list_->SetGraphicsRootDescriptorTable(1, gpu);
    list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const D3D12_VIEWPORT v{0, 0, W, H, 0.0f, 1.0f};
    list_->RSSetViewports(1, &v);
    const D3D12_RECT sc{0, 0, LONG(W), LONG(H)};
    list_->RSSetScissorRects(1, &sc);
    list_->DrawInstanced(3, 1, 0, 0);
  }
  void init_light() {
    if (!present_root_) init_present();
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 3;
    D3D12_ROOT_PARAMETER p[2]{};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    p[0].Constants.Num32BitValues = 12;
    p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[1].DescriptorTable.NumDescriptorRanges = 1;
    p[1].DescriptorTable.pDescriptorRanges = &range;
    p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rsd{};
    rsd.NumParameters = 2;
    rsd.pParameters = p;
    ComPtr<ID3DBlob> blob, error;
    HR(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error));
    HR(device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&light_root_)));
  }
  ID3D12PipelineState* light_pipeline(int which, DXGI_FORMAT format, UINT samples) {
    auto& pso = light_psos_[std::make_tuple(which, int(format), samples)];
    if (pso) return pso.Get();
    static const char* const kEntry[] = {"shade", "blur", "put", "grade", "far"};
    ComPtr<ID3DBlob> ps, errors;
    const HRESULT hr = D3DCompile(kLightHlsl, std::strlen(kLightHlsl), "light", nullptr, nullptr, kEntry[which], "ps_5_0",
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &ps, &errors);
    if (FAILED(hr) && errors) std::fprintf(stderr, "%s\n", static_cast<const char*>(errors->GetBufferPointer()));
    HR(hr);
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = light_root_.Get();
    pd.VS = {present_vs_->GetBufferPointer(), present_vs_->GetBufferSize()};
    pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    pd.SampleMask = UINT_MAX;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.SampleDesc.Count = samples;
    auto& b = pd.BlendState.RenderTarget[0];
    b.RenderTargetWriteMask = 7;  // alpha stays the game's
    if (which == 2 && light_[5] <= 0) {
      b.BlendEnable = TRUE;
      b.SrcBlend = b.SrcBlendAlpha = D3D12_BLEND_ZERO;
      b.DestBlend = D3D12_BLEND_SRC_COLOR;
      b.DestBlendAlpha = D3D12_BLEND_ONE;
      b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    }
    pd.NumRenderTargets = 1;
    pd.RTVFormats[0] = format;
    HR(device_->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&pso)));
    return pso.Get();
  }
  // At the end of a frame's commands.
  void soft_store() {
    soft_end();
    if (const std::uint32_t n = soft_runs_[context_])
      list_->ResolveQueryData(soft_queries_.Get(), D3D12_QUERY_TYPE_OCCLUSION, context_ * kSoftRuns, n, soft_data_.Get(),
                              context_ * kSoftRuns * 8);
  }
  // Once the GPU has done that context's: which runs have enough smoke to be worth it.
  void soft_judge() {
    const std::uint32_t n = soft_runs_[context_];
    soft_runs_[context_] = 0;
    for (std::uint32_t i = n; i < kSoftRuns; ++i) soft_on_[i] = false;
    if (!n) return;
    const D3D12_RANGE range{context_ * kSoftRuns * 8, (context_ * kSoftRuns + n) * 8}, none{};
    std::uint8_t* p = nullptr;
    if (FAILED(soft_data_->Map(0, &range, reinterpret_cast<void**>(&p)))) return;
    const double screen = 1280.0 * 720.0 * double(scale_) * double(scale_);
    for (std::uint32_t i = 0; i < n; ++i) {
      std::uint64_t v;
      std::memcpy(&v, p + range.Begin + i * 8, 8);
      const double screens = double(v) * (soft_was_small_[context_][i] ? 4.0 : 1.0) / screen;
      soft_on_[i] = screens > (soft_on_[i] ? 1.4 : 2.0);  // two limits, so that it does not go back and forth
    }
    soft_data_->Unmap(0, &none);
  }

  void clear_target(Tex& target) {
    ++target.writes;
    Tex& t = drawn(target);
    if (t.depth) {
      transition(t, D3D12_RESOURCE_STATE_DEPTH_WRITE);
      list_->ClearDepthStencilView(t.dsv, D3D12_CLEAR_FLAG_DEPTH, depth_start(), 0, 0, nullptr);
    } else {
      transition(t, D3D12_RESOURCE_STATE_RENDER_TARGET);
      const float zero[4] = {0, 0, 0, 0};
      list_->ClearRenderTargetView(t.rtv, zero, 0, nullptr);
    }
  }
  static TargetKey color_key(std::uint32_t info, std::uint32_t pitch) {
    return TargetKey{0u, info & 0xFFFu, pitch, edram_format((info >> 16) & 0xFu)};
  }
  static TargetKey depth_key(std::uint32_t info, std::uint32_t pitch) { return TargetKey{1u, info & 0xFFFu, pitch, 0u}; }
  Tex& color_target(std::uint32_t info, std::uint32_t pitch, std::uint32_t height) {
    const TargetKey key = color_key(info, pitch);
    return target(key, Use::kColor, color_format(std::get<3>(key)), height);
  }
  Tex& depth_target(std::uint32_t info, std::uint32_t pitch, std::uint32_t height) {
    return target(depth_key(info, pitch), Use::kDepth, DXGI_FORMAT_R32_FLOAT, height);
  }

  // A resolve of a whole target the frame does not come back to: its texture
  // becomes the resolved one, and the target gets another. Nothing is copied.
  bool take_target(const TargetKey& key, Tex& t, std::uint32_t dest, std::uint32_t w, std::uint32_t h) {
    if (no_take_ || t.width != w || t.height != h) return false;
    auto last = last_use_.find(key);
    if (last == last_use_.end() || last->second != draw_no_) return false;
    flatten(t);
    Tex other = pooled(use_of(t), t.width, t.height, t.format, t.scale);
    std::swap(other.many, t.many);
    set_resolved(dest, t);
    resolved_[dest].from_uid = 0;
    t = other;  // its contents do not matter: begin_frame() clears it
    ++t.writes;
    return true;
  }

  void copy_rect(Tex& src, Tex& dst, std::uint32_t x0, std::uint32_t y0, std::uint32_t x1, std::uint32_t y1,
                 std::uint32_t dx, std::uint32_t dy) {
    flatten(src);
    if (src.depth && (x0 || y0 || x1 != src.width || y1 != src.height || dst.width != x1 || dst.height != y1)) {
      // Direct3D 12 copies a depth buffer only whole: copy it to a same-size R32
      // texture first, then the rectangle from there.
      Tex& whole = depth_copies_[src.res.Get()];
      if (!whole.res) whole = texture(src.width, src.height, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_R32_FLOAT,
                                      D3D12_RESOURCE_FLAG_NONE, nullptr, 1, src.scale);
      transition(src, D3D12_RESOURCE_STATE_COPY_SOURCE);
      transition(whole, D3D12_RESOURCE_STATE_COPY_DEST);
      list_->CopyResource(whole.res.Get(), src.res.Get());
      copy_rect(whole, dst, x0, y0, x1, y1, dx, dy);
      return;
    }
    transition(src, D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(dst, D3D12_RESOURCE_STATE_COPY_DEST);
    if (src.depth) {
      list_->CopyResource(dst.res.Get(), src.res.Get());
      return;
    }
    D3D12_TEXTURE_COPY_LOCATION s{}, d{};
    s.pResource = src.res.Get();
    s.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    d.pResource = dst.res.Get();
    d.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    // Both are of one scale. Rounding may leave a row or column out at 1.5 times: never past the end.
    const UINT px = dst.px(dx), py = dst.px(dy);
    const D3D12_BOX box{src.px(x0), src.px(y0), 0, std::min(src.px(x1), src.px(x0) + dst.px(dst.width) - px),
                        std::min(src.px(y1), src.px(y0) + dst.px(dst.height) - py), 1};
    list_->CopyTextureRegion(&d, px, py, 0, &s, &box);
  }

  // ---- Resolves ---------------------------------------------------------------------------
  void resolve(const std::vector<std::uint32_t>& r) {
    slots_dirty_ = ~0u;  // it can replace what a fetch constant's address stands for
    ++lookups_;
    const std::uint32_t ctl = r[RB_COPY_CONTROL];
    const std::uint32_t src = ctl & 7u, command = (ctl >> 20) & 3u;
    const std::uint32_t pitch = target_pitch(r[RB_SURFACE_INFO]);
    const std::uint32_t dest = r[RB_COPY_DEST_BASE] & 0x1FFFF000u;
    const std::uint32_t dw = r[RB_COPY_DEST_PITCH] & 0x3FFFu, dh = (r[RB_COPY_DEST_PITCH] >> 16) & 0x3FFFu;
    const std::uint32_t dfmt = (r[RB_COPY_DEST_INFO] >> 7) & 0x3Fu;
    const std::uint32_t tl = r[PA_SC_WINDOW_SCISSOR_TL], br = r[PA_SC_WINDOW_SCISSOR_BR];
    const std::uint32_t x0 = tl & 0x7FFFu, y0 = (tl >> 16) & 0x7FFFu;
    std::uint32_t x1 = br & 0x7FFFu, y1 = (br >> 16) & 0x7FFFu;
    ++stats_.resolves;
    if (src == 4 && command != 3 && dw && dh && pitch) {  // depth: kept as an R32 texture
      Tex& z = depth_target(r[RB_DEPTH_INFO], pitch, std::max(y1, dh));
      const std::uint32_t w = std::min({x1, z.width, dw}), h = std::min({y1, z.height, dh});
      auto it = resolved_.find(dest);
      const bool fits = it != resolved_.end() && it->second.width == dw && it->second.height == dh &&
                        it->second.format == DXGI_FORMAT_R32_FLOAT && it->second.scale == z.scale;
      resolve_frame_[dest] = frame_no_;
      if (fits && w == dw && h == dh && it->second.from_uid == z.uid && it->second.from_writes == z.writes) {
        // Nothing was drawn into it since the last copy.
      } else if (w == dw && h == dh && take_target(depth_key(r[RB_DEPTH_INFO], pitch), z, dest, dw, dh)) {
        ++resolve_generation_[dest];
      } else {
        if (!fits || it->second.depth) set_resolved(dest, copy_texture(dw, dh, DXGI_FORMAT_R32_FLOAT, z.scale));
        Tex& out = resolved_[dest];
        if (w && h) copy_rect(z, out, 0, 0, w, h, 0, 0);
        out.from_uid = w == dw && h == dh ? z.uid : 0u;
        out.from_writes = z.writes;
        ++resolve_generation_[dest];
      }
      transition(drawn(z), D3D12_RESOURCE_STATE_DEPTH_WRITE);
    }
    if (src < 4 && command != 3 && dw && dh && pitch) {
      const std::uint32_t info = src == 0 ? r[RB_COLOR_INFO] : r[RB_COLOR1_INFO + src - 1];
      Tex& rt = color_target(info, pitch, std::max(y1, dh));
      const DXGI_FORMAT f = rt.format;  // resolves keep the target's format (copies need it)
      (void)dfmt;
      std::uint32_t key = dest;
      const std::uint32_t bpp = bytes_per_pixel(f);
      const std::uint32_t row = ((dw + 31u) & ~31u) * (dfmt == 6 ? 4u : (dfmt == 30 ? 2u : 8u));
      (void)bpp;
      const std::int32_t woff_y = sign15((r[PA_SC_WINDOW_OFFSET] >> 16) & 0x7FFFu);
      int dy = woff_y;
      // Bands of a tiled frame resolve to their rows of one texture.
      for (auto& kv : resolved_) {
        const Tex& im = kv.second;
        if (kv.first >= dest || im.width != dw || im.format != f || im.scale != rt.scale) continue;
        const std::uint32_t off = dest - kv.first;
        if (off % row || off / row >= im.height) continue;
        key = kv.first;
        dy = int(off / row) + woff_y;
        break;
      }
      x1 = std::min({x1, rt.width, dw});
      y1 = std::min({y1, rt.height, dh});
      const bool whole = key == dest && !x0 && !y0 && !dy && x1 == dw && y1 == dh;
      if (!whole || !take_target(color_key(info, pitch), rt, key, dw, dh)) {
        auto it = resolved_.find(key);
        if (it == resolved_.end() || it->second.width != dw || it->second.height < dh || it->second.format != f ||
            it->second.scale != rt.scale)
          set_resolved(key, copy_texture(dw, dh, f, rt.scale));
        Tex& dst = resolved_[key];
        if (x1 > x0 && y1 > y0 && int(y0) + dy >= 0 && std::uint32_t(int(y1) + dy) <= dst.height)
          copy_rect(rt, dst, x0, y0, x1, y1, x0, std::uint32_t(int(y0) + dy));
      }
      ++resolve_generation_[key];
      resolve_frame_[key] = frame_no_;
      last_resolve_ = key;
      transition(drawn(rt), D3D12_RESOURCE_STATE_RENDER_TARGET);
      if ((ctl >> 8) & 1u) {  // colour clear, RB_COLOR_CLEAR read as A8R8G8B8
        const std::uint32_t c = r[RB_COLOR_CLEAR];
        const float cv[4] = {((c >> 16) & 0xFF) / 255.0f, ((c >> 8) & 0xFF) / 255.0f, (c & 0xFF) / 255.0f,
                             (c >> 24) / 255.0f};
        list_->ClearRenderTargetView(drawn(rt).rtv, cv, 0, nullptr);
        ++rt.writes;
      }
    }
    if ((ctl >> 9) & 1u && pitch) {  // depth clear, D24S8 value in RB_DEPTH_CLEAR
      Tex& z = depth_target(r[RB_DEPTH_INFO], pitch, std::max(y1, 16u));
      ++z.writes;
      transition(drawn(z), D3D12_RESOURCE_STATE_DEPTH_WRITE);
      list_->ClearDepthStencilView(drawn(z).dsv, D3D12_CLEAR_FLAG_DEPTH, float(r[RB_DEPTH_CLEAR] >> 8) / 16777215.0f, 0, 0,
                                   nullptr);
    }
  }

  // ---- Textures ---------------------------------------------------------------------------
  struct Level {
    std::vector<std::uint8_t> bytes;
    std::uint32_t w, h, row, rows;  // texels; bytes per row of texels or blocks, and rows
  };
  Tex upload_levels(DXGI_FORMAT format, const std::vector<Level>& levels) {
    Tex t = texture(levels[0].w, levels[0].h, format, format, D3D12_RESOURCE_FLAG_NONE, nullptr,
                    std::uint32_t(levels.size()));
    transition(t, D3D12_RESOURCE_STATE_COPY_DEST);
    const std::uint32_t block = format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_R8_UNORM ? 1u : 4u;
    for (std::size_t i = 0; i < levels.size(); ++i) {
      const Level& l = levels[i];
      const std::uint32_t pitch = (l.row + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) &
                                  ~std::uint32_t(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
      void* where = nullptr;
      const D3D12_GPU_VIRTUAL_ADDRESS at =
          upload(nullptr, std::size_t(pitch) * l.rows, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, &where);
      for (std::uint32_t y = 0; y < l.rows; ++y)
        std::memcpy(static_cast<std::uint8_t*>(where) + std::size_t(y) * pitch, &l.bytes[std::size_t(y) * l.row], l.row);
      D3D12_TEXTURE_COPY_LOCATION s{}, d{};
      s.pResource = ctx().upload.Get();
      s.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
      s.PlacedFootprint.Offset = at - ctx().upload->GetGPUVirtualAddress();
      s.PlacedFootprint.Footprint = {format, (l.w + block - 1) / block * block, (l.h + block - 1) / block * block, 1,
                                     pitch};
      d.pResource = t.res.Get();
      d.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
      d.SubresourceIndex = UINT(i);
      list_->CopyTextureRegion(&d, 0, 0, 0, &s, nullptr);
    }
    return t;
  }
  static Level rgba8_level(const std::vector<std::uint32_t>& px, std::uint32_t w, std::uint32_t h) {
    Level l{std::vector<std::uint8_t>(px.size() * 4), w, h, w * 4, h};
    std::memcpy(l.bytes.data(), px.data(), l.bytes.size());
    return l;
  }
  Tex upload_rgba8(const std::vector<std::uint32_t>& px, std::uint32_t w, std::uint32_t h) {
    return upload_levels(DXGI_FORMAT_R8G8B8A8_UNORM, {rgba8_level(px, w, h)});
  }

  // Whether the frame (or the host's live memory) holds these bytes.
  bool has_guest(std::uint32_t a, std::uint32_t n) const {
    if (live_) return true;
    a &= 0x1FFFFFFFu;
    while (n) {
      const Block* b = find_block(a);
      if (!b) return false;
      const std::uint32_t take = std::min(n, b->address + b->size - a);
      a += take;
      n -= take;
    }
    return true;
  }

  // A texture from guest memory with its mips; DXT blocks go to the GPU as they
  // are, and so do rows of bytes (a video's planes, new ones for each picture).
  Tex guest_texture(const xenos::TextureInfo& t, xenos::Mips mips) {
    if (mips.count && !has_guest(mips.base, mips.bytes)) mips = xenos::Mips{};
    const bool blocks = xenos::is_block_compressed(t.format) && !(t.width & 3u) && !(t.height & 3u);
    const bool bytes = t.format == xenos::k8 && !t.tiled && !t.endian;
    std::vector<Level> levels;
    std::uint64_t name = 0;
    for (std::uint32_t i = 0; i <= mips.count; ++i) {
      const xenos::TextureInfo m = xenos::mip_info(t, mips, i);
      if (blocks) {
        const auto t0 = std::chrono::steady_clock::now();
        std::vector<std::uint8_t> memory(xenos::face_stride(m));
        read_guest(m.base, memory.data(), std::uint32_t(memory.size()));
        const std::uint32_t row = (m.width + 3) / 4 * xenos::element_bytes(m.format);
        levels.push_back({xenos::linear_blocks(m, memory.data()), m.width, m.height, row, (m.height + 3) / 4});
        stats_.ms_textures += ms_since(t0);
        if (!i) ++stats_.decoded;
        if (!i && (pack_.active() || !dump_dir_.empty())) {
          name = texture_name(t.format, t.width, t.height, levels[0].bytes.data(), levels[0].bytes.size());
          if (!dump_dir_.empty()) dump_texture(name, t, levels[0].bytes);
          if (!pack_.has(name)) name = 0;
        }
      } else if (bytes) {
        const auto t0 = std::chrono::steady_clock::now();
        Level l{std::vector<std::uint8_t>(std::size_t(m.width) * m.height), m.width, m.height, m.width, m.height};
        for (std::uint32_t y = 0; y < m.height; ++y)
          read_guest(m.base + y * m.pitch, &l.bytes[std::size_t(y) * m.width], m.width);
        levels.push_back(std::move(l));
        stats_.ms_textures += ms_since(t0);
        if (!i) ++stats_.decoded;
      } else {
        levels.push_back(rgba8_level(decode_texture(m, xenos::face_stride(m)), m.width, m.height));
      }
    }
    const DXGI_FORMAT f = bytes                          ? DXGI_FORMAT_R8_UNORM
                          : !blocks                      ? DXGI_FORMAT_R8G8B8A8_UNORM
                          : t.format == xenos::kDxt1   ? DXGI_FORMAT_BC1_UNORM
                          : t.format == xenos::kDxt2_3 ? DXGI_FORMAT_BC2_UNORM
                                                         : DXGI_FORMAT_BC3_UNORM;
    Tex out = upload_levels(f, levels);
    out.swizzle = xenos::rgba_swizzle(t);
    if (out.swizzle != 0x688) view_texture(out, std::uint32_t(levels.size()));  // not x, y, z, w
    if (name) {
      out.better = name;
      if (const TexturePack::Loaded* l = pack_.find(name, frame_no_)) put_better(out, *l);
    }
    out.guest_base = t.base & 0x1FFFFFFFu;
    out.guest_bytes = xenos::face_stride(t);
    out.mips_base = mips.base & 0x1FFFFFFFu;
    out.mips_bytes = mips.bytes;
    return out;
  }

  Tex* texture2d(const std::uint32_t* d) {
    const std::uint32_t base = d[1] & 0x1FFFF000u;
    const std::uint32_t w = (d[2] & 0x1FFFu) + 1, h = ((d[2] >> 13) & 0x1FFFu) + 1;
    auto rit = resolved_.find(base);
    if (rit != resolved_.end()) {  // a texture the frame resolved earlier
      Tex& src = rit->second;
      if (src.width == w && src.height == h) return &src;
      const auto key = std::make_tuple(w, h, resolve_generation_[base]);
      auto& subs = sub_textures_[base];
      auto sit = subs.find(key);
      if (sit != subs.end()) return &sit->second;
      for (auto old = subs.begin(); old != subs.end();) {  // copies of what was resolved here before
        if (std::get<2>(old->first) == std::get<2>(key)) { ++old; continue; }
        drop(old->second);
        old = subs.erase(old);
      }
      Tex& out = subs[key] = copy_texture(w, h, src.format, src.scale);
      copy_rect(src, out, 0, 0, std::min(w, src.width), std::min(h, src.height), 0, 0);
      return &out;
    }
    std::uint32_t dd[6];
    std::memcpy(dd, d, sizeof dd);
    const xenos::TextureInfo t = xenos::parse_fetch(dd);
    const xenos::Mips mips = xenos::parse_mips(dd, t);
    const auto key = std::make_tuple(base, t.format | mips.count << 8 | t.swizzle << 12, w, h);
    auto it = textures_.find(key);
    if (it != textures_.end()) return it->second ? &*it->second : &dummy2d_;
    if (!t.valid) {
      ++stats_.texture_fallbacks;
      textures_[key] = nullptr;
      return &dummy2d_;
    }
    ++stats_.textures;
    return &*(textures_[key] = std::make_unique<Tex>(guest_texture(t, mips)));
  }

  // A cube map: six faces one after another in memory (+X, -X, +Y, -Y, +Z, -Z),
  // as a six-slice texture with a cube view. nullptr: not decodable (null view).
  Tex* texture_cube(const std::uint32_t* d) {
    std::uint32_t dd[6];
    std::memcpy(dd, d, sizeof dd);
    const xenos::TextureInfo t = xenos::parse_fetch(dd);
    const auto key = std::make_tuple(t.base & 0x1FFFF000u, t.format, t.width, t.height);
    auto it = cubes_.find(key);
    if (it != cubes_.end()) return it->second ? &*it->second : nullptr;
    if (!t.valid || t.width != t.height) {
      ++stats_.texture_fallbacks;
      cubes_[key] = nullptr;
      return nullptr;
    }
    const std::uint32_t stride = xenos::face_stride(t), w = t.width, h = t.height;
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = w;
    rd.Height = h;
    rd.DepthOrArraySize = 6;
    rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rd.SampleDesc.Count = 1;
    auto tex = std::make_unique<Tex>();
    tex->width = w;
    tex->height = h;
    tex->uid = ++next_uid_;
    tex->guest_base = t.base & 0x1FFFFFFFu;
    tex->guest_bytes = stride * 6;
    tex->format = DXGI_FORMAT_R8G8B8A8_UNORM;
    tex->state = D3D12_RESOURCE_STATE_COPY_DEST;
    HR(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, tex->state, nullptr, IID_PPV_ARGS(&tex->res)));
    const std::uint32_t pitch = (w * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) &
                                ~std::uint32_t(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
    for (std::uint32_t face = 0; face < 6; ++face) {
      xenos::TextureInfo f = t;
      f.base = t.base + face * stride;
      const auto px = decode_texture(f, stride);
      void* where = nullptr;
      const D3D12_GPU_VIRTUAL_ADDRESS at =
          upload(nullptr, std::size_t(pitch) * h, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, &where);
      for (std::uint32_t y = 0; y < h; ++y)
        std::memcpy(static_cast<std::uint8_t*>(where) + std::size_t(y) * pitch, &px[std::size_t(y) * w], w * 4);
      D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
      src.pResource = ctx().upload.Get();
      src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
      src.PlacedFootprint.Offset = at - ctx().upload->GetGPUVirtualAddress();
      src.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, w, h, 1, pitch};
      dst.pResource = tex->res.Get();
      dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
      dst.SubresourceIndex = face;
      list_->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sd.TextureCube.MipLevels = 1;
    if (!free_slots_.empty()) {
      tex->slot = int(free_slots_.back());
      free_slots_.pop_back();
    } else {
      tex->slot = int(srv_count_++);
    }
    tex->srv = cpu_srv(std::uint32_t(tex->slot));
    device_->CreateShaderResourceView(tex->res.Get(), &sd, tex->srv);
    ++stats_.textures;
    return &*(cubes_[key] = std::move(tex));
  }

  // A shader-visible table of 128 texture views (1D, 2D, 3D, cube), shared by draws
  // that bind the same 2D textures.
  D3D12_GPU_DESCRIPTOR_HANDLE texture_table(const std::vector<Tex*>& tex2d, const std::vector<Tex*>& cubes) {
    const TableKey<64>& key = srv_key_;  // their uids
    auto it = srv_tables_.find(key);
    if (it != srv_tables_.end()) return it->second;
    if (gpu_srv_count_ + 129 > (context_ + 1) * (kGpuSrvs / kContexts)) {  // one more for present()
      std::fprintf(stderr, "descriptor heap full\n");
      std::exit(1);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = gpu_srv_heap_->GetCPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = gpu_srv_heap_->GetGPUDescriptorHandleForHeapStart();
    cpu.ptr += SIZE_T(gpu_srv_count_) * srv_size_;
    gpu.ptr += UINT64(gpu_srv_count_) * srv_size_;
    gpu_srv_count_ += 128;
    for (UINT i = 0; i < 128; ++i) {
      D3D12_CPU_DESCRIPTOR_HANDLE dst = cpu;
      dst.ptr += SIZE_T(i) * srv_size_;
      const UINT table = i / 32, slot = i % 32;
      const D3D12_CPU_DESCRIPTOR_HANDLE src =
          table == 1 ? tex2d[slot]->srv
          : table == 3 ? (cubes[slot] ? cubes[slot]->srv : null_srv_[2])
                       : null_srv_[table == 0 ? 0 : 1];
      device_->CopyDescriptorsSimple(1, dst, src, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }
    return srv_tables_[key] = gpu;
  }

  std::uint32_t sampler_key(const std::uint32_t* d) {
    if ((d[0] & 3u) != 2u) return 0;  // not a texture
    const std::uint32_t cx = (d[0] >> 10) & 7u, cy = (d[0] >> 13) & 7u;
    const std::uint32_t mag = (d[3] >> 19) & 3u, min = (d[3] >> 21) & 3u;
    // Mip filter (2: only the largest), anisotropy (2 .. 5: 2x .. 16x), LOD bias in 1/32.
    const std::uint32_t mip = (d[3] >> 23) & 3u, aniso = (d[3] >> 25) & 7u, bias = (d[4] >> 12) & 0x3FFu;
    return cx | cy << 3 | mag << 6 | min << 8 | mip << 10 | aniso << 12 | (mip < 2 ? bias : 0u) << 15;
  }

  D3D12_CPU_DESCRIPTOR_HANDLE sampler(std::uint32_t key) {
    auto it = samplers_.find(key);
    if (it != samplers_.end()) return it->second;
    const std::uint32_t cx = key & 7u, cy = (key >> 3) & 7u, mag = (key >> 6) & 3u, min = (key >> 8) & 3u;
    D3D12_SAMPLER_DESC sd{};
    const bool lmag = mag != 0, lmin = min != 0;
    sd.Filter = lmin ? (lmag ? D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT : D3D12_FILTER_MIN_LINEAR_MAG_MIP_POINT)
                     : (lmag ? D3D12_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_POINT);
    const std::uint32_t mip = (key >> 10) & 3u, aniso = (key >> 12) & 7u;
    if (mip == 1) sd.Filter = D3D12_FILTER(int(sd.Filter) | int(D3D12_FILTER_MIN_MAG_POINT_MIP_LINEAR));
    if (aniso >= 2 && aniso <= 5) {
      sd.Filter = D3D12_FILTER_ANISOTROPIC;
      sd.MaxAnisotropy = 1u << (aniso - 1);
    }
    if (aniso_ > 1 && lmin && lmag && mip < 2) {
      sd.Filter = D3D12_FILTER_ANISOTROPIC;
      sd.MaxAnisotropy = std::max(UINT(aniso_), sd.MaxAnisotropy);
    }
    sd.AddressU = address_mode(cx);
    sd.AddressV = address_mode(cy);
    sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sd.MaxLOD = mip < 2 ? D3D12_FLOAT32_MAX : 0.0f;
    sd.MipLODBias = float(std::int32_t((key >> 15) << 22) >> 22) / 32.0f;
    sd.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    if (samplers_.size() >= kCpuSamplers) {
      std::fprintf(stderr, "too many samplers\n");
      std::exit(1);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE h = cpu_sampler_heap_->GetCPUDescriptorHandleForHeapStart();
    h.ptr += SIZE_T(samplers_.size()) * sampler_size_;
    device_->CreateSampler(&sd, h);
    return samplers_[key] = h;
  }

  D3D12_GPU_DESCRIPTOR_HANDLE sampler_table(const TableKey<32>& keys) {
    auto it = sampler_tables_.find(keys);
    if (it != sampler_tables_.end()) return it->second;
    if (gpu_sampler_count_ + 32 > kGpuSamplers) {  // tables are kept across frames: start over
      submit();
      sampler_tables_.clear();
      gpu_sampler_count_ = 0;
    }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = gpu_sampler_heap_->GetCPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = gpu_sampler_heap_->GetGPUDescriptorHandleForHeapStart();
    cpu.ptr += SIZE_T(gpu_sampler_count_) * sampler_size_;
    gpu.ptr += UINT64(gpu_sampler_count_) * sampler_size_;
    gpu_sampler_count_ += 32;
    for (UINT i = 0; i < 32; ++i) {
      D3D12_CPU_DESCRIPTOR_HANDLE dst = cpu;
      dst.ptr += SIZE_T(i) * sampler_size_;
      device_->CopyDescriptorsSimple(1, dst, sampler(keys[i]), D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    }
    return sampler_tables_[keys] = gpu;
  }

  // ---- Pipelines ----------------------------------------------------------------------------
  // A capture shader's DXIL as an index into blobs_ (stable across frames), or ~0u.
  std::uint32_t shader_index(bool pixel, std::uint32_t id, std::uint32_t interp) {
    const auto k = std::make_tuple(pixel, id, interp);
    auto it = shader_ids_.find(k);
    if (it != shader_ids_.end()) return it->second;
    auto sh = cap_->shaders.find(id);
    // Ids are of one frame only; the microcode at an address is mostly the same
    // for as long as a scene lasts, and comparing it is much cheaper than the rest.
    SeenShader* seen = nullptr;
    if (sh != cap_->shaders.end()) {
      seen = &seen_shaders_[std::uint64_t(interp | (pixel ? 1u << 31 : 0u)) << 32 | sh->second.address];
      if (seen->index != ~0u && seen->code == sh->second.code) return shader_ids_[k] = seen->index;
    }
    std::string key;
    std::vector<std::uint8_t> dxil;
    std::uint32_t index = ~0u;
    if (src_.get(pixel, id, sh == cap_->shaders.end() ? nullptr : &sh->second, interp, key, dxil)) {
      auto g = blob_ids_.find(key);
      index = g != blob_ids_.end() ? g->second : add_blob(key, std::move(dxil));
    }
    if (seen) {
      seen->index = index;
      if (index != ~0u) seen->code = sh->second.code;
    }
    return shader_ids_[k] = index;
  }
  struct SeenShader {
    std::vector<std::uint8_t> code;
    std::uint32_t index = ~0u;
  };
  std::unordered_map<std::uint64_t, SeenShader> seen_shaders_;

  // The same, through a small table for the ones this frame already looked up.
  struct KnownShader {
    std::uint32_t when = 0, id, interp, index;
  };
  std::vector<KnownShader> known_shaders_ = std::vector<KnownShader>(2048);
  // In a pixel shader's `interp`: the variant for draws without alpha test. Every
  // translated shader holds the console's alpha test, and a shader that may drop
  // pixels keeps the GPU from skipping hidden ones.
  static constexpr std::uint32_t kSolid = 1u << 30;
  // In a vertex shader's: it exports only as many interpolators as the low bits say, those
  // its pixel shader reads. Without it all sixteen and two colours, for the geometry shader.
  static constexpr std::uint32_t kTrim = 1u << 29;
  std::uint32_t known_shader(bool pixel, std::uint32_t id, std::uint32_t interp) {
    KnownShader& k = known_shaders_[(id * 4 + (pixel ? 1 : (interp & 0x1Fu) * 262) + (interp & kSolid ? 2 : 0)) %
                                    known_shaders_.size()];
    if (k.when != frame_no_ + 1 || k.id != id || k.interp != interp) {
      const std::uint32_t index = shader_index(pixel, id, interp);
      k.when = frame_no_ + 1;
      k.id = id;
      k.interp = interp;
      k.index = index;
    }
    return k.index;
  }

  std::uint32_t add_blob(const std::string& key, std::vector<std::uint8_t>&& dxil) {
    const std::uint32_t index = std::uint32_t(blobs_.size());
    blobs_.push_back(std::move(dxil));
    blob_names_.push_back(key);
    blob_ids_[key] = index;
    return index;
  }

  // A draw that only writes depth needs no pixel shader, unless the shader drops
  // pixels or moves their depth; without one the GPU fills depth much faster.
  // Looks for a kill opcode or an export to the depth register in every 12-byte
  // slot of the microcode, whatever the slot holds: a chance match only keeps
  // the shader.
  static constexpr std::uint32_t kNoShader = 0xFFFFFFFEu;
  bool shapes_depth(std::uint32_t index, std::uint32_t id) {
    auto known = shapes_depth_.find(index);
    if (known != shapes_depth_.end()) return known->second;
    bool shapes = true;
    auto sh = cap_->shaders.find(id);
    if (sh != cap_->shaders.end() && !sh->second.code.empty()) {
      shapes = false;
      const std::vector<std::uint8_t>& code = sh->second.code;
      auto word = [&](std::size_t at) {
        return (std::uint32_t(code[at]) << 24) | (std::uint32_t(code[at + 1]) << 16) |
               (std::uint32_t(code[at + 2]) << 8) | code[at + 3];
      };
      for (std::size_t at = 0; at + 12 <= code.size() && !shapes; at += 12) {
        const std::uint32_t w0 = word(at), scalar = w0 >> 26, vector = (word(at + 8) >> 24) & 31u;
        shapes = (scalar >= 35 && scalar <= 39) || (vector >= 24 && vector <= 27) ||
                 (((w0 >> 15) & 1u) && ((w0 & 63u) == 61u || ((w0 >> 8) & 63u) == 61u));
      }
    }
    return shapes_depth_[index] = shapes;
  }

  struct PipelineKey {
    std::uint32_t vs, ps, topology, restart, rect, color_format, depth, blend, mask, depthctl, cull;
    // depth: bit 0, there is a depth buffer; from bit 4, the samples per pixel when several
    bool operator<(const PipelineKey& o) const {
      return std::tie(vs, ps, topology, restart, rect, color_format, depth, blend, mask, depthctl, cull) <
             std::tie(o.vs, o.ps, o.topology, o.restart, o.rect, o.color_format, o.depth, o.blend, o.mask,
                      o.depthctl, o.cull);
    }
  };

  ID3D12PipelineState* pipeline(const PipelineKey& k) {
    auto it = pipelines_.find(k);
    if (it != pipelines_.end()) return it->second.Get();
    if (background_) return ordered_pipeline(k);
    ComPtr<ID3D12PipelineState> p = create_pipeline(k);
    if (p) list_pipeline(k);
    return (pipelines_[k] = p).Get();
  }

  // Background mode: threads create the pipelines. The first draws that need
  // one wait for it, all together at most kPipelineWaitMs per frame (most take
  // less); after that they are left out until it is ready.
  static constexpr double kPipelineWaitMs = 8.0;
  struct Job {
    PipelineKey k;
    const std::vector<std::uint8_t>*vs, *ps;
  };
  ID3D12PipelineState* ordered_pipeline(const PipelineKey& k) {
    std::unique_lock<std::mutex> g(jobs_lock_);
    if (ordered_.insert(k).second) {
      ++stats_.new_pipelines;
      jobs_.push_back({k, &blobs_[k.vs], k.ps == kNoShader ? nullptr : &blobs_[k.ps]});
      if (job_workers_.empty())
        for (int i = 0; i < 2; ++i) job_workers_.emplace_back([this] { make_pipelines(); });
      jobs_ready_.notify_one();
    }
    auto done = made_.find(k);
    if (done == made_.end() && pipeline_wait_ > 0) {
      const auto t0 = std::chrono::steady_clock::now();
      jobs_done_.wait_for(g, std::chrono::duration<double, std::milli>(pipeline_wait_),
                          [&] { return (done = made_.find(k)) != made_.end(); });
      pipeline_wait_ -= std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    }
    if (done == made_.end()) return nullptr;
    const ComPtr<ID3D12PipelineState> p = done->second;
    made_.erase(done);
    ordered_.erase(k);
    g.unlock();
    if (p) list_pipeline(k);
    return (pipelines_[k] = p).Get();
  }
  void make_pipelines() {
    std::unique_lock<std::mutex> g(jobs_lock_);
    for (;;) {
      jobs_ready_.wait(g, [&] { return jobs_stop_ || !jobs_.empty(); });
      if (jobs_stop_) return;
      const Job j = jobs_.front();
      jobs_.pop_front();
      g.unlock();
      ComPtr<ID3D12PipelineState> p = create_pipeline(j.k, j.vs, j.ps);
      g.lock();
      made_[j.k] = p;
      jobs_done_.notify_all();
    }
  }

  // Only reads the renderer's state: preload() calls it from several threads.
  ComPtr<ID3D12PipelineState> create_pipeline(const PipelineKey& k) const {
    const std::string s = pipeline_line(k);
    return create_pipeline(k, &blobs_[k.vs], k.ps == kNoShader ? nullptr : &blobs_[k.ps],
                           std::wstring(s.begin(), s.end()).c_str());
  }
  ComPtr<ID3D12PipelineState> create_pipeline(const PipelineKey& k, const std::vector<std::uint8_t>* vs_code,
                                              const std::vector<std::uint8_t>* ps_code,
                                              const wchar_t* name = nullptr) const {
    const auto& vs = *vs_code;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = root_.Get();
    pd.VS = {vs.data(), vs.size()};
    if (ps_code) pd.PS = {ps_code->data(), ps_code->size()};
    if (k.rect) pd.GS = {rect_gs_.data(), rect_gs_.size()};
    D3D12_RENDER_TARGET_BLEND_DESC& b = pd.BlendState.RenderTarget[0];
    const std::uint32_t cs = k.blend & 0x1Fu, co = (k.blend >> 5) & 7u, cd = (k.blend >> 8) & 0x1Fu;
    const std::uint32_t as = (k.blend >> 16) & 0x1Fu, ao = (k.blend >> 21) & 7u, ad = (k.blend >> 24) & 0x1Fu;
    b.BlendEnable = !(cs == 1 && cd == 0 && co == 0 && as == 1 && ad == 0 && ao == 0);
    b.SrcBlend = blend_factor(cs, false);
    b.DestBlend = blend_factor(cd, false);
    b.BlendOp = blend_op(co);
    b.SrcBlendAlpha = blend_factor(as, true);
    b.DestBlendAlpha = blend_factor(ad, true);
    b.BlendOpAlpha = blend_op(ao);
    b.RenderTargetWriteMask = UINT8(k.mask & 0xFu);
    pd.SampleMask = UINT_MAX;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    // PA_SU_SC_MODE_CNTL: bit 0 culls front faces, bit 1 back faces, bit 2 set
    // when clockwise triangles are the front ones.
    pd.RasterizerState.CullMode = (k.cull & 1u)   ? D3D12_CULL_MODE_FRONT
                                  : (k.cull & 2u) ? D3D12_CULL_MODE_BACK
                                                  : D3D12_CULL_MODE_NONE;
    pd.RasterizerState.FrontCounterClockwise = !(k.cull & 4u);
    pd.RasterizerState.DepthClipEnable = TRUE;
    pd.DepthStencilState.DepthEnable = (k.depthctl >> 1) & 1u;
    pd.DepthStencilState.DepthWriteMask =
        ((k.depthctl >> 2) & 1u) ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
    // Xenos and Direct3D share the order of the compare functions (Never ... Always).
    pd.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC(((k.depthctl >> 4) & 7u) + 1);
    if ((k.depth & 1u) && !pd.DepthStencilState.DepthEnable && pd.DepthStencilState.DepthWriteMask) {
      pd.DepthStencilState.DepthEnable = TRUE;  // write without test: always pass
      pd.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    }
    pd.IBStripCutValue = k.restart ? D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFFFFFF
                                   : D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE(k.topology);
    pd.NumRenderTargets = k.color_format ? 1 : 0;
    pd.RTVFormats[0] = DXGI_FORMAT(k.color_format);
    pd.DSVFormat = (k.depth & 1u) ? DXGI_FORMAT_D32_FLOAT : DXGI_FORMAT_UNKNOWN;
    pd.SampleDesc.Count = std::max(1u, k.depth >> 4);
    ComPtr<ID3D12PipelineState> p;
#if defined(__ID3D12PipelineLibrary_INTERFACE_DEFINED__)  // not in older MinGW headers
    if (name && library_ && SUCCEEDED(library_->LoadGraphicsPipeline(name, &pd, IID_PPV_ARGS(&p)))) return p;
#endif
    const HRESULT hr = device_->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&p));
#if defined(__ID3D12PipelineLibrary_INTERFACE_DEFINED__)
    if (SUCCEEDED(hr) && name && library_ && SUCCEEDED(library_->StorePipeline(name, p.Get()))) ++library_new_;
#endif
    if (FAILED(hr)) {
      std::fprintf(stderr, "[replay] pipeline vs %u ps %u failed: 0x%08lX\n", k.vs, k.ps,
                   static_cast<unsigned long>(hr));
      return nullptr;
    }
    return p;
  }

  std::string pipeline_line(const PipelineKey& k) const {
    char s[256];
    std::snprintf(s, sizeof s, "%s %s %x %x %x %x %x %x %x %x %x", blob_names_[k.vs].c_str(),
                  k.ps == kNoShader ? "-" : blob_names_[k.ps].c_str(),
                  k.topology, k.restart, k.rect, k.color_format, k.depth, k.blend, k.mask, k.depthctl, k.cull);
    return s;
  }
  // What the driver made of the pipelines, kept beside the list (pipelines.bin) so that
  // only the first start is slow. Another GPU or driver starts a new one.
#if !defined(__ID3D12PipelineLibrary_INTERFACE_DEFINED__)
  void open_library(const std::string&) {}
  void close_library(const std::string&) {}
#else
  void open_library(const std::string& path) {
    ComPtr<ID3D12Device1> device;
    if (FAILED(device_.As(&device))) return;
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
      std::fseek(f, 0, SEEK_END);
      const long size = std::ftell(f);
      std::fseek(f, 0, SEEK_SET);
      library_bytes_.resize(size > 0 ? std::size_t(size) : 0);
      if (std::fread(library_bytes_.data(), 1, library_bytes_.size(), f) != library_bytes_.size()) library_bytes_.clear();
      std::fclose(f);
    }
    if (library_bytes_.empty() ||
        FAILED(device->CreatePipelineLibrary(library_bytes_.data(), library_bytes_.size(), IID_PPV_ARGS(&library_)))) {
      library_.Reset();
      library_bytes_.clear();
      if (FAILED(device->CreatePipelineLibrary(nullptr, 0, IID_PPV_ARGS(&library_)))) library_.Reset();
    }
  }
  void close_library(const std::string& path) {
    if (library_ && library_new_) {
      std::vector<std::uint8_t> out(library_->GetSerializedSize());
      const std::string part = path + ".part";
      std::FILE* f = SUCCEEDED(library_->Serialize(out.data(), out.size())) ? std::fopen(part.c_str(), "wb") : nullptr;
      if (f) {
        const bool whole = std::fwrite(out.data(), 1, out.size(), f) == out.size();
        if (std::fclose(f) == 0 && whole) {
          std::remove(path.c_str());
          std::rename(part.c_str(), path.c_str());
        }
      }
      std::fprintf(stderr, "[render] %u new pipelines kept, %.1f MB\n", library_new_.load(), double(out.size()) / 1048576.0);
    }
    library_.Reset();
    library_bytes_ = {};
    library_new_ = 0;
  }
#endif

  // The pipeline list: one line per pipeline, the names of its shaders and the
  // rest of its key. Lines are only ever added.
  void list_pipeline(const PipelineKey& k) {
    const std::string path = src_.pipeline_list();
    if (path.empty() || !background_) return;  // only a host that will preload it
    if (std::FILE* f = std::fopen(path.c_str(), "a")) {
      std::fprintf(f, "%s\n", pipeline_line(k).c_str());
      std::fclose(f);
    }
  }

  unsigned preload(const std::function<void(unsigned, unsigned)>& progress) {
    const std::string path = src_.pipeline_list();
    std::FILE* f = path.empty() ? nullptr : std::fopen(path.c_str(), "r");
    if (!f) return 0;
    std::vector<PipelineKey> keys;
    auto blob = [&](const char* name) {
      auto g = blob_ids_.find(name);
      if (g != blob_ids_.end()) return g->second;
      std::vector<std::uint8_t> dxil;
      return src_.by_key(name, dxil) ? add_blob(name, std::move(dxil)) : ~0u;
    };
    char vs[64], ps[64], line[256];
    while (std::fgets(line, sizeof line, f)) {
      PipelineKey k{};
      if (std::sscanf(line, "%63s %63s %x %x %x %x %x %x %x %x %x", vs, ps, &k.topology, &k.restart, &k.rect,
                      &k.color_format, &k.depth, &k.blend, &k.mask, &k.depthctl, &k.cull) != 11)
        continue;
      const std::uint32_t samples = k.depth >> 4;
      if (samples > 1 && samples != aa_) continue;  // of another setting
      k.vs = blob(vs);
      k.ps = std::strcmp(ps, "-") == 0 ? kNoShader : blob(ps);
      auto add = [&] {
        if (k.vs != ~0u && k.ps != ~0u && !(k.rect && rect_gs_.empty()) && !pipelines_.count(k)) {
          pipelines_[k] = nullptr;
          keys.push_back(k);
        }
      };
      add();
      // A pipeline met without several samples may be needed with them now.
      if (aa_ > 1 && !samples && (k.color_format == DXGI_FORMAT_R16G16B16A16_FLOAT || !k.color_format)) {
        k.depth |= aa_ << 4;
        add();
      }
    }
    std::fclose(f);
    const std::string kept = path.substr(0, path.find_last_of('.')) + ".bin";
    if (background_) open_library(kept);
    std::vector<ComPtr<ID3D12PipelineState>> made(keys.size());
    std::atomic<unsigned> next{0}, done{0};
    std::vector<std::thread> workers;
    const unsigned n = std::max(1u, std::thread::hardware_concurrency());
    for (unsigned i = 0; i < n; ++i)
      workers.emplace_back([&] {
        for (unsigned j; (j = next++) < keys.size(); ++done) made[j] = create_pipeline(keys[j]);
      });
    while (done < keys.size()) {
      if (progress) progress(done, unsigned(keys.size()));
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    for (auto& w : workers) w.join();
    unsigned ok = 0;
    for (std::size_t j = 0; j < keys.size(); ++j) {
      pipelines_[keys[j]] = made[j];
      ok += made[j] != nullptr;
    }
    close_library(kept);
    // Our own passes, which would otherwise be compiled in the middle of the game.
    if (soft_mode_ && !soft_root_) init_soft();
    if (light_[1] > 0) {
      if (!light_root_) init_light();
      light_pipeline(4, DXGI_FORMAT_R32_FLOAT, 1);
      light_pipeline(0, DXGI_FORMAT_R16G16_FLOAT, 1);
      light_pipeline(1, DXGI_FORMAT_R16G16_FLOAT, 1);
      for (const UINT samples : {1u, UINT(aa_)}) {
        light_pipeline(2, DXGI_FORMAT_R16G16B16A16_FLOAT, samples);
        light_pipeline(3, DXGI_FORMAT_R8G8B8A8_UNORM, samples);
      }
    }
    return ok;
  }

  // ---- Draws ------------------------------------------------------------------------------
  std::uint32_t mem32(std::uint32_t addr) const {
    std::uint32_t v;
    read_guest(addr & 0x1FFFFFFCu, reinterpret_cast<std::uint8_t*>(&v), 4);
    return v;
  }

  bool build_indices(const Draw& d, const std::vector<std::uint32_t>& r, std::uint32_t prim,
                     std::vector<std::uint32_t>& out, bool& restart) {
    const std::uint32_t count = d.initiator >> 16, source = (d.initiator >> 6) & 3u;
    const bool is32 = (d.initiator >> 11) & 1u;
    const std::uint32_t endian = d.index_size >> 30;
    std::vector<std::uint32_t>& idx = index_scratch_;
    idx.resize(count);
    if (source == 0) {
      // One read for the whole index buffer (not a block lookup per index).
      const std::uint32_t base = d.index_base & 0x1FFFFFFFu;
      const std::uint32_t start = base & ~3u;
      const std::uint64_t end = (std::uint64_t(base) + std::uint64_t(count) * (is32 ? 4u : 2u) + 3u) & ~3ull;
      index_words_.resize(std::size_t((end - start) / 4));
      if (!index_words_.empty())
        read_guest(start, reinterpret_cast<std::uint8_t*>(index_words_.data()), std::uint32_t(end - start));
      if (!is32 && endian == 1 && !(base & 1u)) {  // nearly all of them
        const std::uint8_t* p = reinterpret_cast<const std::uint8_t*>(index_words_.data()) + (base - start);
        std::uint32_t* o = idx.data();
        for (std::uint32_t i = 0; i < count; ++i) o[i] = std::uint32_t(p[2 * i]) << 8 | p[2 * i + 1];
      } else for (std::uint32_t i = 0; i < count; ++i) {
        if (is32) {
          idx[i] = (gpu_swap(index_words_[(base + 4 * i - start) / 4], endian));
        } else {
          const std::uint32_t a = base + 2 * i;
          const std::uint32_t w = gpu_swap(index_words_[(a - start) / 4], endian);
          idx[i] = ((a & 2u) ? (w >> 16) : (w & 0xFFFFu));
        }
      }
    } else if (source == 2) {
      for (std::uint32_t i = 0; i < count; ++i) idx[i] = i;
    } else {
      return false;
    }
    restart = (r[PA_SU_SC_MODE_CNTL] >> 21) & 1u;
    if (restart) {
      const std::uint32_t reset = is32 ? r[VGT_MULTI_PRIM_IB_RESET_INDX] : (r[VGT_MULTI_PRIM_IB_RESET_INDX] & 0xFFFFu);
      for (auto& v : idx)
        if (v == reset) v = 0xFFFFFFFFu;
    }
    if (prim == 13) {  // quad list -> two triangles per quad
      for (std::size_t q = 0; q + 3 < idx.size(); q += 4)
        for (int k : {0, 1, 2, 0, 2, 3}) out.push_back(idx[q + std::size_t(k)]);
      restart = false;
    } else if (prim == 5) {  // triangle fan -> list (restarts begin a new fan)
      std::size_t start = 0;
      for (std::size_t i = 0; i <= idx.size(); ++i) {
        if (i < idx.size() && idx[i] != 0xFFFFFFFFu) continue;
        for (std::size_t k = start + 1; k + 1 < i; ++k) {
          out.push_back(idx[start]);
          out.push_back(idx[k]);
          out.push_back(idx[k + 1]);
        }
        start = i + 1;
      }
      restart = false;
    } else {
      out.swap(idx);
    }
    return true;
  }

  // The draw's indices as a 32-bit list on the GPU. Ones that stay the same are
  // kept from their second use on; ones the game rewrites go through the ring.
  bool draw_indices(const Draw& d, const std::vector<std::uint32_t>& r, std::uint32_t prim,
                    D3D12_GPU_VIRTUAL_ADDRESS& at, std::uint32_t& count, bool& restart) {
    const std::uint32_t n = d.initiator >> 16, source = (d.initiator >> 6) & 3u;
    const bool reset = (r[PA_SU_SC_MODE_CNTL] >> 21) & 1u;
    const TableKey<5> key{d.initiator, source ? 0u : d.index_base, d.index_size >> 30, reset,
                          reset ? r[VGT_MULTI_PRIM_IB_RESET_INDX] : 0u};
    if (indices_.size() > 100000) indices_.clear();
    auto found = indices_.try_emplace(key, Indices{frame_no_, frame_no_, 0, false, 0});
    Indices& e = found.first->second;
    bool keep = !found.second;
    if (keep && e.checked != frame_no_) {
      e.checked = frame_no_;
      const std::uint32_t base = d.index_base & 0x1FFFFFFFu, bytes = n * (((d.initiator >> 11) & 1u) ? 4u : 2u);
      if (!source && bytes) {
        const std::uint32_t last = std::min(base + bytes - 1, kMemorySize - 1) >> 12;
        for (std::uint32_t p = base >> 12; p <= last && keep; ++p) keep = page_changed_[p] <= e.built;
      }
      if (!keep) {
        e.built = frame_no_;
        e.at = 0;
      }
    }
    if (keep && e.at) {
      at = e.at;
      count = e.count;
      restart = e.restart;
      return true;
    }
    std::vector<std::uint32_t>& idx = index_out_;
    idx.clear();
    if (!build_indices(d, r, prim, idx, restart) || idx.empty()) return false;
    count = std::uint32_t(idx.size());
    const std::size_t bytes = idx.size() * 4;
    if (keep && bytes <= kIndexPool / 4) {
      if (!index_pool_ || index_pool_at_ + bytes > kIndexPool) {  // full: start over in a new one
        if (index_pool_) ctx().retired.push_back(index_pool_);
        index_pool_ = buffer(kIndexPool, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        const D3D12_RANGE none{0, 0};
        HR(index_pool_->Map(0, &none, reinterpret_cast<void**>(&index_pool_map_)));
        index_pool_at_ = 0;
        indices_.clear();
        indices_[key] = Indices{frame_no_, frame_no_, 0, false, 0};
      }
      Indices& kept = indices_[key];
      std::memcpy(index_pool_map_ + index_pool_at_, idx.data(), bytes);
      kept.at = at = index_pool_->GetGPUVirtualAddress() + index_pool_at_;
      kept.built = frame_no_;
      kept.count = count;
      kept.restart = restart;
      index_pool_at_ += bytes;
      return true;
    }
    at = upload(idx.data(), bytes, 4);
    return true;
  }

  void draw(const Draw& d, const std::vector<std::uint32_t>& r) {
    const std::uint32_t mode = r[RB_MODECONTROL] & 7u;
    if (grade_uid_) light_grade();
    if (mode == 6) {
      soft_end();
      light_scene(r);
      if (gpu_prof_) {
        char b[160];
        std::snprintf(b, sizeof b, "resolve %u: control %08X dest %08X %ux%u pitch %u", stats_.resolves, r[RB_COPY_CONTROL],
                      r[RB_COPY_DEST_BASE], r[RB_COPY_DEST_PITCH] & 0x3FFFu, (r[RB_COPY_DEST_PITCH] >> 16) & 0x3FFFu,
                      r[RB_SURFACE_INFO] & 0x3FFFu);
        mark(b);
      }
      resolve(r);
      return;
    }
    const std::uint32_t prim = d.initiator & 0x3Fu;
    if (prim == 1) {
      ++stats_.skipped_points;
      return;
    }
    D3D12_PRIMITIVE_TOPOLOGY topology;
    D3D12_PRIMITIVE_TOPOLOGY_TYPE type;
    bool rect = false;
    switch (prim) {
      case 2: topology = D3D_PRIMITIVE_TOPOLOGY_LINELIST; type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE; break;
      case 3: topology = D3D_PRIMITIVE_TOPOLOGY_LINESTRIP; type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE; break;
      case 4: case 5: case 13:
        topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST; type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; break;
      case 6: topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP; type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; break;
      case 8:
        topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST; type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        rect = true;
        break;
      default: ++stats_.skipped_other; return;
    }
    if ((mode != 4 && mode != 5) || (rect && rect_gs_.empty())) {
      ++stats_.skipped_other;
      return;
    }
    // Interpolator count; above it, 1 + the register that receives the pixel
    // position when the shader asks for it (param gen).
    std::uint32_t ps_inputs = ((r[SQ_PROGRAM_CNTL] >> 20) & 0xFu) + 1;
    if (r[SQ_PROGRAM_CNTL] & (1u << 18)) ps_inputs |= (((r[SQ_CONTEXT_MISC] >> 8) & 0xFFu) + 1) << 8;
    const std::uint32_t cc = r[RB_COLORCONTROL];
    const bool alpha_test = ((cc >> 3) & 1u) && ((cc & 7u) == 4u || (cc & 7u) == 6u);
    std::uint32_t ps_index = alpha_test || no_solid_ ? ~0u : known_shader(true, d.ps, ps_inputs | kSolid);
    if (ps_index == ~0u) ps_index = known_shader(true, d.ps, ps_inputs);
    if (ps_index == ~0u) {
      ++stats_.missing_shader;
      return;
    }
    std::uint32_t pitch = target_pitch(r[RB_SURFACE_INFO]);
    if (!pitch) {
      ++stats_.skipped_other;
      return;
    }
    const std::uint32_t tl = r[PA_SC_WINDOW_SCISSOR_TL], br = r[PA_SC_WINDOW_SCISSOR_BR];
    const std::uint32_t sbr = r[PA_SC_SCREEN_SCISSOR_BR];
    std::uint32_t x0 = tl & 0x7FFFu, y0 = (tl >> 16) & 0x7FFFu;
    std::uint32_t x1 = std::min(br & 0x7FFFu, sbr & 0x7FFFu), y1 = std::min((br >> 16) & 0x7FFFu, (sbr >> 16) & 0x7FFFu);
    // Pixels of the target to one of the draw's.
    float grow = 1.0f;
    if (const std::uint32_t real = quick_clear_surface(r, d.initiator);
        real && targets_.count(depth_key(r[RB_DEPTH_INFO], real))) {
      pitch = real;
      grow = 2.0f;
      x0 *= 2, y0 *= 2, x1 *= 2, y1 *= 2;
    }
    const std::uint32_t height = std::clamp(y1, 16u, 2048u);
    const std::uint32_t mask = r[RB_COLOR_MASK] & 0xFu;
    const std::uint32_t depthctl = r[RB_DEPTHCONTROL];
    const bool wants_depth = (depthctl & 6u) || mode == 5;
    const std::uint32_t by[5] = {r[RB_COLOR_INFO], r[RB_DEPTH_INFO], pitch, height, mode | (wants_depth ? 8u : 0u)};
    if (target_when_ != lookups_ || std::memcmp(by, target_by_, sizeof by) != 0) {
      color_now_ = mode == 4 ? &color_target(by[0], pitch, height) : nullptr;
      depth_now_ = wants_depth ? &depth_target(by[1], pitch, height) : nullptr;
      target_when_ = lookups_;
      std::memcpy(target_by_, by, sizeof by);
    }
    Tex *color = color_now_, *depth = depth_now_;
    if (!color && !depth) {
      ++stats_.skipped_other;
      return;
    }
    const bool soft = soft_can(r, color, depth, grow, mask, type == D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE && !rect);
    if (soft_run_ && (!soft || color->uid != soft_color_of_ || depth->uid != soft_depth_of_)) soft_end();
    // Textures (may record copies, so before the draw's own commands).
    // Only the slots whose fetch constant changed since the last draw are looked up.
    const std::uint32_t slots = slots_dirty_;
    slots_dirty_ = 0;
    // All of them after a resolve and at the start: what they are may have changed in place.
    bool bind_all = slots == ~0u, samplers_changed = bind_all;
    std::uint32_t changed = 0;
    for (std::uint32_t s = 0; s < 32; ++s) {
      if (!((slots >> s) & 1u)) continue;
      const std::uint32_t* f = &r[FETCH_CONSTANTS + s * 6];
      std::uint32_t sampler = 0;
      Tex *tex = &dummy2d_, *cube = nullptr;
      if ((f[0] & 3u) == 2u) {  // a texture, not vertex buffers
        std::uint32_t h = 0;
        for (int i = 0; i < 6; ++i) h = (h ^ f[i]) * 0x9E3779B1u, h ^= h >> 15;
        Fetched& e = fetched_[h % fetched_.size()];
        if (e.when != lookups_ || std::memcmp(e.d, f, sizeof e.d) != 0) {
          const std::uint32_t kind = (f[5] >> 9) & 3u;
          std::memcpy(e.d, f, sizeof e.d);
          e.sampler = sampler_key(f);
          e.tex = kind == 1u ? texture2d(f) : &dummy2d_;
          e.cube = kind == 3u ? texture_cube(f) : nullptr;
          e.when = lookups_;
          bind_all = true;  // it may have copied from one that is bound
        }
        sampler = e.sampler;
        tex = e.tex;
        cube = e.cube;
      }
      if (samp_[s] != sampler) samplers_changed = true;
      samp_[s] = sampler;
      if (tex2d_[s] != tex || cubes_now_[s] != cube) changed |= 1u << s;
      tex2d_[s] = tex;
      cubes_now_[s] = cube;
    }
    if (bind_all) changed = ~0u;
    if (changed) {
      const auto kRead = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
      for (std::uint32_t s = 0; s < 32; ++s) {
        if (!((changed >> s) & 1u)) continue;
        transition(*tex2d_[s], kRead);
        if (cubes_now_[s]) transition(*cubes_now_[s], kRead);
        srv_key_[s] = tex2d_[s]->uid;
        srv_key_[32 + s] = cubes_now_[s] ? cubes_now_[s]->uid : 0u;
      }
      srv_now_ = texture_table(tex2d_, cubes_now_);
    }
    if (samplers_changed) sampler_now_ = sampler_table(samp_);

    if (soft && !soft_run_) soft_begin(*color, *depth);
    std::uint32_t blend = r[RB_BLENDCONTROL0], write = mask;
    if (soft && soft_small_) {  // it goes to the small target from here on
      color = &soft_color_;
      depth = &soft_depth_;
      blend = soft_blend(blend);
      write = 0xFu;
    }

    // Constants and state, shared with the last draw where they are the same.
    WosState st{};
    std::memcpy(st.fetch, &r[FETCH_CONSTANTS], sizeof st.fetch);
    for (int i = 0; i < 32; ++i) {
      const std::uint32_t v = r[LOOP_CONSTANTS + std::uint32_t(i)];
      st.loops[i][0] = int(v & 0xFFu);
      st.loops[i][1] = int((v >> 8) & 0xFFu);
      st.loops[i][2] = int(std::int8_t((v >> 16) & 0xFFu));
    }
    std::memcpy(st.bools, &r[BOOL_CONSTANTS], sizeof st.bools);
    if (alpha_test) {
      st.spec |= 2u;  // SPEC_CONSTANT_ALPHA_TEST
      st.alpha_threshold = as_float(r[RB_ALPHA_REF]);
    }
    st.pixel_shrink = 1.0f - 1.0f / (color ? color : depth)->scale;
    st.vertex_index_offset = float(std::int32_t(r[VGT_INDX_OFFSET]));
    const std::uint32_t vte = r[PA_CL_VTE_CNTL];
    const float xs = (vte & 1u) ? as_float(r[PA_CL_VPORT_XSCALE]) : 1.0f;
    const float xo = (vte & 2u) ? as_float(r[PA_CL_VPORT_XSCALE + 1]) : 0.0f;
    const float ys = (vte & 4u) ? as_float(r[PA_CL_VPORT_XSCALE + 2]) : 1.0f;
    const float yo = (vte & 8u) ? as_float(r[PA_CL_VPORT_XSCALE + 3]) : 0.0f;
    const float zs = (vte & 16u) ? as_float(r[PA_CL_VPORT_XSCALE + 4]) : 1.0f;
    const float zo = (vte & 32u) ? as_float(r[PA_CL_VPORT_XSCALE + 5]) : 0.0f;
    Tex* target = color ? color : depth;
    const float W = float(target->width) / grow, H = float(target->height) / grow;
    // Direct3D's clip space has +y up (Vulkan's points down), so y flips here.
    st.pos_scale[0] = 2.0f * xs / W;
    st.pos_scale[1] = -2.0f * ys / H;
    st.pos_scale[2] = zs;
    st.pos_offset[0] = 2.0f * xo / W - 1.0f;
    st.pos_offset[1] = 1.0f - 2.0f * yo / H;
    const float finer = grow > 1.0f ? 1.0f : target->scale;  // half a pixel is half of ours
    if (!(r[PA_SU_VTX_CNTL] & 1u)) {  // pixel centres at whole numbers, as in Direct3D 9: here they are at .5
      st.pos_offset[0] += 1.0f / (W * finer);
      st.pos_offset[1] -= 1.0f / (H * finer);
    }
    st.pos_offset[2] = zo;
    // A full ring starts over and forgets the shared ones: make room for all first.
    // (A quad list's six 32-bit indices per four are the most a draw has.)
    if (upload_at_ + 2 * 4096 + sizeof st + std::size_t(d.initiator >> 16) * 12 + 1024 > kUploadSize) submit();
    D3D12_GPU_VIRTUAL_ADDRESS ib_at = 0;
    std::uint32_t index_count = 0;
    bool restart = false;
    if (!draw_indices(d, r, prim, ib_at, index_count, restart)) {
      ++stats_.skipped_other;
      return;
    }
    if (prim != 6 && prim != 3) restart = false;
    if (!vs_const_at_) vs_const_at_ = upload(&r[ALU_CONSTANTS], 4096, 256);
    if (!ps_const_at_) ps_const_at_ = upload(&r[ALU_CONSTANTS + 0x400], 4096, 256);
    if (!state_at_ || std::memcmp(&st, &state_now_, sizeof st) != 0) {
      state_at_ = upload(&st, sizeof st, 256);
      std::memcpy(&state_now_, &st, sizeof st);
    }

    // Only polygons have faces; rectangle lists are never culled.
    const std::uint32_t cull = diag_ == 5 || rect || type != D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE || !(r[PA_SU_SC_MODE_CNTL] & 3u)
                                   ? 0u : r[PA_SU_SC_MODE_CNTL] & 7u;
    PipelineKey k{~0u, ps_index, std::uint32_t(type), restart ? 1u : 0u, rect ? 1u : 0u,
                  color ? std::uint32_t(color->format) : 0u, (depth ? 1u : 0u) | (pitch >> 16) << 4, blend, write,
                  depthctl & 0x76u, cull};
    if (!color && !(st.spec & 2u) && !no_depth_only_ && !shapes_depth(ps_index, d.ps)) k.ps = kNoShader;
    if (!rect) k.vs = known_shader(false, d.vs, kTrim | (k.ps == kNoShader ? 0u : ps_inputs & 0xFFu));
    if (k.vs == ~0u) k.vs = known_shader(false, d.vs, 16);  // until the smaller one is translated
    if (k.vs == ~0u) {
      ++stats_.missing_shader;
      return;
    }
    if (!pipeline_now_ || pipeline_by_ < k || k < pipeline_by_) {
      pipeline_now_ = pipeline(k);
      pipeline_by_ = k;
    }
    ID3D12PipelineState* p = pipeline_now_;
    if (!p) {
      ++stats_.missing_shader;
      return;
    }
    const Tex *color_view = color ? &drawn(*color) : nullptr, *depth_view = depth ? &drawn(*depth) : nullptr;
    if (color) transition(drawn(*color), D3D12_RESOURCE_STATE_RENDER_TARGET);
    if (depth) transition(drawn(*depth), D3D12_RESOURCE_STATE_DEPTH_WRITE);
    if (color) ++color->writes;
    if (depth && (depthctl & 6u) == 6u && ((depthctl >> 4) & 7u) != 0) ++depth->writes;  // tested, written, not "never"
    if (gpu_prof_) {
      char b[200];
      std::snprintf(b, sizeof b, "draws into %s %ux%u fmt %u depth %s blend %d z %X mask %X%s", color ? "colour" : "-",
                    target->width, target->height, color ? unsigned(color->format) : 0u, depth ? "yes" : "no",
                    (r[RB_BLENDCONTROL0] & 0x1FFF1FFFu) != 0x00010001u, depthctl & 0x76u, mask,
                    gpu_prof_ > 1 ? (" vs " + std::to_string(d.vs) + " ps " + std::to_string(d.ps)).c_str() : "");
      mark(b);
    }
    // Only what differs from the last draw is set again.
    const bool fresh = bind_heaps_;
    Bound& n = bound_;
    if (fresh) {
      ID3D12DescriptorHeap* heaps[] = {gpu_srv_heap_.Get(), gpu_sampler_heap_.Get()};
      list_->SetDescriptorHeaps(2, heaps);
      list_->SetGraphicsRootSignature(root_.Get());
      list_->SetGraphicsRootShaderResourceView(3, shared_->GetGPUVirtualAddress());
      bind_heaps_ = false;
    }
    auto differs = [fresh](auto& was, const auto& now) {
      if (!fresh && std::memcmp(&was, &now, sizeof was) == 0) return false;
      std::memcpy(&was, &now, sizeof was);
      return true;
    };
    const std::uint32_t color_uid = color ? color_view->uid : 0u, depth_uid = depth ? depth_view->uid : 0u;
    if (differs(n.color, color_uid) | differs(n.depth, depth_uid))
      list_->OMSetRenderTargets(color ? 1 : 0, color ? &color_view->rtv : nullptr, FALSE, depth ? &depth_view->dsv : nullptr);
    if (differs(n.pso, p)) list_->SetPipelineState(p);
    if (differs(n.vs, vs_const_at_)) list_->SetGraphicsRootConstantBufferView(0, vs_const_at_);
    if (differs(n.ps, ps_const_at_)) list_->SetGraphicsRootConstantBufferView(1, ps_const_at_);
    if (differs(n.state, state_at_)) list_->SetGraphicsRootConstantBufferView(2, state_at_);
    if (differs(n.srv, srv_now_.ptr)) list_->SetGraphicsRootDescriptorTable(4, srv_now_);
    if (differs(n.samplers, sampler_now_.ptr)) list_->SetGraphicsRootDescriptorTable(5, sampler_now_);
    if (differs(n.topology, topology)) list_->IASetPrimitiveTopology(topology);
    const D3D12_INDEX_BUFFER_VIEW ibv{ib_at, UINT(index_count * 4), DXGI_FORMAT_R32_UINT};
    if (differs(n.ib, ib_at) | differs(n.indices, ibv.SizeInBytes)) list_->IASetIndexBuffer(&ibv);
    const float PW = float(target->px(target->width)), PH = float(target->px(target->height));
    const D3D12_VIEWPORT v{0, 0, PW, PH, 0.0f, 1.0f};
    if (differs(n.w, PW) | differs(n.h, PH)) list_->RSSetViewports(1, &v);
    x1 = std::min(x1, target->width);
    y1 = std::min(y1, target->height);
    if (x0 >= x1 || y0 >= y1) {
      x0 = y0 = 0;
      x1 = target->width;
      y1 = target->height;
    }
    if (diag_ == 1 || diag_ == 2) x1 = x0 + 1, y1 = y0 + 1;  // WOS_RENDER_DIAG=1: what is left is vertex work
    const D3D12_RECT sc{LONG(target->px(x0)), LONG(target->px(y0)), LONG(target->px(x1)), LONG(target->px(y1))};
    if (differs(n.scissor, sc)) list_->RSSetScissorRects(1, &sc);
    float bc[4];
    for (int i = 0; i < 4; ++i) bc[i] = as_float(r[RB_BLEND_RED + std::uint32_t(i)]);
    if (differs(n.blend, bc)) list_->OMSetBlendFactor(bc);
    if (diag_ != 3) list_->DrawIndexedInstanced(diag_ == 2 ? 3u : index_count, 1, 0, 0, 0);
    ++stats_.drawn;
    if (light_[1] > 0 && color && color->width == 1280u) {
      if (color->format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
        if (!light_done_) scene_uid_ = color->uid;
      } else if (light_done_ && !grade_done_ && color->format == DXGI_FORMAT_R8G8B8A8_UNORM) {
        grade_done_ = true;
        grade_uid_ = color->uid;  // the frame's first draw into it puts the picture there
      }
    }
  }

  // ---- Readback ---------------------------------------------------------------------------
  std::vector<std::uint32_t> read_rgba8(Tex& t, float exposure) {
    const std::uint32_t tw = t.px(t.width), th = t.px(t.height);
    const DXGI_FORMAT f = t.format;
    const std::uint32_t bpp = bytes_per_pixel(f);
    const std::uint32_t pitch = (tw * bpp + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) &
                                ~std::uint32_t(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
    ComPtr<ID3D12Resource> rb = buffer(std::uint64_t(pitch) * th, D3D12_HEAP_TYPE_READBACK,
                                       D3D12_RESOURCE_STATE_COPY_DEST);
    transition(t, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION s{}, d{};
    s.pResource = t.res.Get();
    s.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    d.pResource = rb.Get();
    d.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    d.PlacedFootprint.Footprint = {f, tw, th, 1, pitch};
    list_->CopyTextureRegion(&d, 0, 0, 0, &s, nullptr);
    submit();
    std::uint8_t* map = nullptr;
    HR(rb->Map(0, nullptr, reinterpret_cast<void**>(&map)));
    std::vector<std::uint32_t> px(std::size_t(tw) * th);
    auto to8 = [](float v) { return std::uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    for (std::uint32_t y = 0; y < th; ++y) {
      const std::uint8_t* row = map + std::size_t(y) * pitch;
      for (std::uint32_t x = 0; x < tw; ++x) {
        std::uint32_t& out = px[std::size_t(y) * tw + x];
        if (f == DXGI_FORMAT_R8G8B8A8_UNORM) {
          std::memcpy(&out, row + x * 4, 4);
          out |= 0xFF000000u;
        } else if (f == DXGI_FORMAT_R16G16B16A16_FLOAT) {
          std::uint16_t h[4];
          std::memcpy(h, row + x * 8, 8);
          out = to8(half(h[0]) * exposure) | to8(half(h[1]) * exposure) << 8 | to8(half(h[2]) * exposure) << 16 |
                0xFF000000u;
        } else {  // other formats: first channel as grey
          float v = 0;
          if (f == DXGI_FORMAT_R32_FLOAT || f == DXGI_FORMAT_R32G32_FLOAT) {
            std::memcpy(&v, row + x * bpp, 4);
          } else if (f == DXGI_FORMAT_R16G16_FLOAT) {
            std::uint16_t h;
            std::memcpy(&h, row + x * 4, 2);
            v = half(h);
          } else {
            std::uint32_t w;
            std::memcpy(&w, row + x * 4, 4);
            v = float(w & 1023u) / 1023.0f;
          }
          const std::uint32_t g = to8(v);
          out = g | g << 8 | g << 16 | 0xFF000000u;
        }
      }
    }
    rb->Unmap(0, nullptr);
    return px;
  }

  // ---- Presenting ---------------------------------------------------------------------------
  bool present(ID3D12Resource* target, DXGI_FORMAT format, D3D12_RESOURCE_STATES state, float exposure) {
    auto it = resolved_.find(last_resolve_);
    if (!last_resolve_ || it == resolved_.end() || !it->second.res) return false;
    Tex& pic = it->second;
    if (!present_root_) init_present();
    ID3D12PipelineState* pso = present_pipeline(format);
    if (!pso) return false;
    const D3D12_RESOURCE_DESC td = target->GetDesc();
    const float W = float(td.Width), H = float(td.Height);
    // Fit the picture, keeping its shape (bars on the sides or top and bottom).
    const float scale = std::min(W / float(pic.width), H / float(pic.height));
    const float w = float(pic.width) * scale, h = float(pic.height) * scale;
    if (state != D3D12_RESOURCE_STATE_RENDER_TARGET) barrier(target, state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    transition(pic, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    D3D12_RENDER_TARGET_VIEW_DESC rv{};
    rv.Format = format;
    rv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = present_rtv_->GetCPUDescriptorHandleForHeapStart();
    device_->CreateRenderTargetView(target, &rv, rtv);
    const float black[4] = {0, 0, 0, 1};
    list_->ClearRenderTargetView(rtv, black, 0, nullptr);
    // The picture's view goes after this frame's tables in the shader-visible heap.
    if (gpu_srv_count_ + 1 > (context_ + 1) * (kGpuSrvs / kContexts)) return false;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = gpu_srv_heap_->GetCPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = gpu_srv_heap_->GetGPUDescriptorHandleForHeapStart();
    cpu.ptr += SIZE_T(gpu_srv_count_) * srv_size_;
    gpu.ptr += UINT64(gpu_srv_count_) * srv_size_;
    ++gpu_srv_count_;
    device_->CopyDescriptorsSimple(1, cpu, pic.srv, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    ID3D12DescriptorHeap* heaps[] = {gpu_srv_heap_.Get()};
    list_->SetDescriptorHeaps(1, heaps);
    bind_heaps_ = true;
    list_->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    list_->SetGraphicsRootSignature(present_root_.Get());
    list_->SetPipelineState(pso);
    const float c[4] = {exposure, 0, 0, 0};
    list_->SetGraphicsRoot32BitConstants(0, 4, c, 0);
    list_->SetGraphicsRootDescriptorTable(1, gpu);
    list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const D3D12_VIEWPORT v{(W - w) * 0.5f, (H - h) * 0.5f, w, h, 0.0f, 1.0f};
    list_->RSSetViewports(1, &v);
    const D3D12_RECT sc{0, 0, LONG(td.Width), LONG(td.Height)};
    list_->RSSetScissorRects(1, &sc);
    list_->DrawInstanced(3, 1, 0, 0);
    if (state != D3D12_RESOURCE_STATE_RENDER_TARGET) barrier(target, D3D12_RESOURCE_STATE_RENDER_TARGET, state);
    flush();
    return true;
  }

  void init_present() {
    auto compile = [](const char* entry, const char* profile) {
      ComPtr<ID3DBlob> code, errors;
      const HRESULT hr = D3DCompile(kPresentHlsl, std::strlen(kPresentHlsl), "present", nullptr, nullptr, entry,
                                    profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
      if (FAILED(hr) && errors) std::fprintf(stderr, "%s\n", static_cast<const char*>(errors->GetBufferPointer()));
      HR(hr);
      return code;
    };
    present_vs_ = compile("vs", "vs_5_0");
    present_ps_ = compile("ps", "ps_5_0");
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1;
    D3D12_ROOT_PARAMETER p[2]{};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    p[0].Constants.Num32BitValues = 4;
    p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[1].DescriptorTable.NumDescriptorRanges = 1;
    p[1].DescriptorTable.pDescriptorRanges = &range;
    p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC ss{};
    ss.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    ss.AddressU = ss.AddressV = ss.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    ss.MaxLOD = D3D12_FLOAT32_MAX;
    ss.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rsd{};
    rsd.NumParameters = 2;
    rsd.pParameters = p;
    rsd.NumStaticSamplers = 1;
    rsd.pStaticSamplers = &ss;
    ComPtr<ID3DBlob> blob, error;
    HR(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error));
    HR(device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&present_root_)));
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = 1;
    HR(device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&present_rtv_)));
  }

  ID3D12PipelineState* present_pipeline(DXGI_FORMAT format) {
    auto it = present_psos_.find(format);
    if (it != present_psos_.end()) return it->second.Get();
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = present_root_.Get();
    pd.VS = {present_vs_->GetBufferPointer(), present_vs_->GetBufferSize()};
    pd.PS = {present_ps_->GetBufferPointer(), present_ps_->GetBufferSize()};
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.SampleMask = UINT_MAX;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1;
    pd.RTVFormats[0] = format;
    pd.SampleDesc.Count = 1;
    ComPtr<ID3D12PipelineState> pso;
    if (FAILED(device_->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&pso)))) {
      std::fprintf(stderr, "[render] present pipeline for format %d failed\n", int(format));
      pso = nullptr;
    }
    return (present_psos_[format] = pso).Get();
  }

  std::vector<std::uint32_t> present_offscreen(std::uint32_t w, std::uint32_t h, float exposure) {
    D3D12_CLEAR_VALUE cv{};
    cv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    Tex t = texture(w, h, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM,
                    D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, &cv);
    std::vector<std::uint32_t> px;
    if (present(t.res.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, t.state, exposure)) px = read_rgba8(t, 1.0f);
    drop(t);
    submit();
    return px;
  }

  const std::uint8_t* glance(std::uint32_t w, std::uint32_t h) {
    if (!glance_.res || glance_.width != w || glance_.height != h) {
      wait_idle();
      if (glance_.res) drop(glance_);
      D3D12_CLEAR_VALUE cv{};
      cv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
      glance_ = texture(w, h, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM,
                        D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, &cv);
      glance_pitch_ = (w * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~std::uint32_t(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
      glance_data_ = buffer(std::uint64_t(glance_pitch_) * h, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
      glance_fence_ = 0;
    }
    if (glance_fence_) {
      if (fence_->GetCompletedValue() < glance_fence_) return nullptr;
      glance_fence_ = 0;
      std::uint8_t* p = nullptr;
      if (FAILED(glance_data_->Map(0, nullptr, reinterpret_cast<void**>(&p)))) return nullptr;
      glance_px_.resize(std::size_t(w) * h * 4);
      for (std::uint32_t y = 0; y < h; ++y)
        std::memcpy(glance_px_.data() + std::size_t(y) * w * 4, p + std::size_t(y) * glance_pitch_, std::size_t(w) * 4);
      const D3D12_RANGE none{};
      glance_data_->Unmap(0, &none);
      return glance_px_.data();
    }
    if (!present(glance_.res.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, glance_.state, 1.0f)) return nullptr;
    transition(glance_, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION s{}, d{};
    s.pResource = glance_.res.Get();
    s.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    d.pResource = glance_data_.Get();
    d.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    d.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, w, h, 1, glance_pitch_};
    list_->CopyTextureRegion(&d, 0, 0, 0, &s, nullptr);
    flush();
    glance_fence_ = fence_value_;
    return nullptr;
  }

  static constexpr std::uint32_t kUploadSize = 128u << 20;  // per context; one that fills up waits for the GPU
  static constexpr std::uint32_t kCpuSrvs = 65536, kGpuSrvs = 1000000, kCpuSamplers = 1024, kGpuSamplers = 2048,
                                 kRtvs = 256;
  static constexpr D3D12_RESOURCE_STATES kSharedState = D3D12_RESOURCE_STATES(
      int(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) | int(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE));

  ShaderSource& src_;
  bool warp_;
  const Capture* cap_ = nullptr;
  const std::uint8_t* live_ = nullptr;
  std::uint32_t frame_no_ = 0;
  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  Context contexts_[kContexts];
  std::uint32_t context_ = 0;
  ComPtr<ID3D12QueryHeap> queries_;
  ComPtr<ID3D12Resource> query_data_;
  UINT64 gpu_hz_ = 0;
  ComPtr<ID3D12GraphicsCommandList> list_;
  ComPtr<ID3D12Fence> fence_;
  UINT64 fence_value_ = 0;
  HANDLE event_ = nullptr;
  ComPtr<ID3D12RootSignature> root_;
  ComPtr<ID3D12DescriptorHeap> cpu_srv_heap_, gpu_srv_heap_, cpu_sampler_heap_, gpu_sampler_heap_, rtv_heap_,
      dsv_heap_;
  UINT srv_size_ = 0, sampler_size_ = 0, rtv_size_ = 0, dsv_size_ = 0;
  std::uint32_t srv_count_ = 0, gpu_srv_count_ = 0, gpu_sampler_count_ = 0, rtv_count_ = 0, dsv_count_ = 0;
  std::vector<std::uint32_t> free_slots_;
  std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> free_rtvs_, free_dsvs_;
  D3D12_CPU_DESCRIPTOR_HANDLE null_srv_[3]{};
  ComPtr<ID3D12Resource> shared_;
  std::uint64_t upload_at_ = 0;
  bool bind_heaps_ = true;
  Tex dummy2d_;
  TexturePack pack_;
  std::string dump_dir_ = std::getenv("WOS_TEXTURE_DUMP") ? std::getenv("WOS_TEXTURE_DUMP") : "";
  std::set<std::uint64_t> dumped_;
  std::vector<std::uint8_t> rect_gs_;
  std::map<std::uint32_t, bool> shapes_depth_;  // by pixel shader blob: shapes_depth()
  bool no_depth_only_ = std::getenv("WOS_RENDER_KEEP_PS") != nullptr;  // WOS_RENDER_KEEP_PS=1: never drop one
  std::map<std::tuple<bool, std::uint32_t, std::uint32_t>, std::uint32_t> shader_ids_;  // this frame's
  std::map<std::string, std::uint32_t> blob_ids_;
  std::deque<std::vector<std::uint8_t>> blobs_;  // a deque: the background threads keep references
  bool background_ = false;
  double pipeline_wait_ = 0;  // ms this frame may still wait for pipelines
  std::mutex jobs_lock_;
  std::condition_variable jobs_ready_, jobs_done_;
  std::deque<Job> jobs_;
  std::set<PipelineKey> ordered_;
  std::map<PipelineKey, ComPtr<ID3D12PipelineState>> made_;
  std::vector<std::thread> job_workers_;
  bool jobs_stop_ = false;
  std::vector<std::string> blob_names_;  // their cache keys
  std::map<PipelineKey, ComPtr<ID3D12PipelineState>> pipelines_;
  std::map<std::uint32_t, D3D12_CPU_DESCRIPTOR_HANDLE> samplers_;
  std::unordered_map<TableKey<32>, D3D12_GPU_DESCRIPTOR_HANDLE, TableHash> sampler_tables_;
  std::unordered_map<TableKey<64>, D3D12_GPU_DESCRIPTOR_HANDLE, TableHash> srv_tables_;
  std::map<TargetKey, std::uint32_t> planned_, planned_loose_, planned_width_;
  std::map<TargetKey, std::size_t> last_use_;  // the last draw or resolve that needs a target's contents
  std::size_t draw_no_ = 0;
  bool no_take_ = std::getenv("WOS_RENDER_COPY") != nullptr;  // WOS_RENDER_COPY=1: resolves always copy
  std::map<TargetKey, Tex> targets_;
  std::map<TargetKey, Tex> many_;  // what those with several samples per pixel are drawn into
  // WOS_RENDER_AA=2, 4 or 8: samples per pixel where the game itself draws with four.
  std::uint32_t aa_ = [] {
    const char* v = std::getenv("WOS_RENDER_AA");
    const int n = v ? std::atoi(v) : 1;
    return n == 2 || n == 4 || n == 8 ? std::uint32_t(n) : 1u;
  }();
  // WOS_RENDER_ANISO=2 .. 16: at least so much for all textures with smaller versions, for
  // streets and walls seen at a low angle.
  const int aniso_ = std::getenv("WOS_RENDER_ANISO") ? std::clamp(std::atoi(std::getenv("WOS_RENDER_ANISO")), 1, 16) : 1;
#if defined(__ID3D12PipelineLibrary_INTERFACE_DEFINED__)
  ComPtr<ID3D12PipelineLibrary> library_;
#endif
  std::vector<std::uint8_t> library_bytes_;  // library_ reads from them
  mutable std::atomic<unsigned> library_new_{0};
  ComPtr<ID3D12PipelineState> flatten_pso_;
  std::map<std::uint32_t, Tex> resolved_;
  std::vector<std::pair<std::uint64_t, Tex>> pool_;  // copy_texture()'s, and the frame they were dropped in
  std::map<std::uint32_t, std::uint32_t> resolve_frame_;
  std::map<ID3D12Resource*, Tex> depth_copies_;
  std::map<std::uint32_t, std::uint32_t> resolve_generation_;
  std::map<std::uint32_t, std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, Tex>> sub_textures_;
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>, std::unique_ptr<Tex>> textures_;
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>, std::unique_ptr<Tex>> cubes_;
  std::map<std::uint32_t, const Block*> mem_index_;
  std::vector<std::uint32_t> index_scratch_, index_out_;
  std::vector<std::uint32_t> index_words_;  // build_indices scratch
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint64_t> block_hash_;
  std::vector<std::uint8_t> page_dirty_;  // pages of guest memory this frame changed
  std::uint32_t next_uid_ = 0;
  std::vector<Band> bands_;  // per draw of this frame
  int diag_ = std::getenv("WOS_RENDER_DIAG") ? std::atoi(std::getenv("WOS_RENDER_DIAG")) : 0;
  // WOS_RENDER_SOFT=0: smoke always at full size, 1: always at half, otherwise when there is much.
  const int soft_mode_ = std::getenv("WOS_RENDER_SOFT") ? std::atoi(std::getenv("WOS_RENDER_SOFT")) : 2;
  bool soft_on_[kSoftRuns]{}, soft_run_ = false, soft_small_ = false, soft_counting_ = false;
  std::uint32_t soft_color_of_ = 0, soft_depth_of_ = 0;
  std::uint32_t soft_runs_[kContexts]{};
  bool soft_was_small_[kContexts][kSoftRuns]{};
  Tex soft_color_, soft_depth_;
  ComPtr<ID3D12RootSignature> soft_root_;
  ComPtr<ID3D12PipelineState> soft_up_, soft_down_;
  ComPtr<ID3D12QueryHeap> soft_queries_;
  // WOS_RENDER_LIGHT="radius strength contrast colour sharpness show view light warm": see kLightHlsl.
  // Strength 0 (or nothing) is the game's own picture.
  const std::array<float, 9> light_ = [] {
    std::array<float, 9> v{0, 0, 0, 0, 0, 0, 0.7f, 0, 0};
    if (const char* e = std::getenv("WOS_RENDER_LIGHT"))
      std::sscanf(e, "%f %f %f %f %f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7],
                  &v[8]);
    return v;
  }();
  bool light_done_ = false, grade_done_ = false;
  std::uint32_t scene_uid_ = 0, grade_uid_ = 0;
  Tex shade_[3], graded_;
  ComPtr<ID3D12RootSignature> light_root_;
  std::map<std::tuple<int, int, UINT>, ComPtr<ID3D12PipelineState>> light_psos_;
  ComPtr<ID3D12Resource> soft_data_;
  Tex glance_;
  ComPtr<ID3D12Resource> glance_data_;
  std::uint32_t glance_pitch_ = 0;
  UINT64 glance_fence_ = 0;
  std::vector<std::uint8_t> glance_px_;
  const bool no_solid_ = std::getenv("WOS_RENDER_NO_SOLID") != nullptr;
  int gpu_prof_ = std::getenv("WOS_RENDER_GPUPROF") ? std::atoi(std::getenv("WOS_RENDER_GPUPROF")) : 0;
  ComPtr<ID3D12QueryHeap> mark_heap_, work_heap_;
  bool work_open_ = false;
  ComPtr<ID3D12Resource> mark_data_, work_data_;
  std::vector<std::string> marks_[kContexts];
  std::string mark_label_;
  // What the last draw bound, for the next one to share.
  std::uint32_t slots_dirty_ = ~0u;  // fetch constant slots to look up again
  std::vector<Tex*> tex2d_ = std::vector<Tex*>(32), cubes_now_ = std::vector<Tex*>(32);
  TableKey<32> samp_{};
  TableKey<64> srv_key_{};
  // The textures and sampler of a fetch constant, until a resolve or a new frame
  // (lookups_) can change them: most draws come back to ones seen before.
  struct Fetched {
    std::uint32_t d[6], when = 0, sampler;
    Tex *tex, *cube;
  };
  std::uint32_t lookups_ = 0;
  std::vector<Fetched> fetched_ = std::vector<Fetched>(4096);
  // The targets of the last draw, with what they were looked up by.
  std::uint32_t target_when_ = 0, target_by_[5]{};
  Tex *color_now_ = nullptr, *depth_now_ = nullptr;
  PipelineKey pipeline_by_{};
  ID3D12PipelineState* pipeline_now_ = nullptr;
  // What the command list has set (bind_heaps_: nothing yet).
  struct Bound {
    std::uint32_t color, depth;  // uids
    ID3D12PipelineState* pso;
    D3D12_GPU_VIRTUAL_ADDRESS vs, ps, state, ib;
    UINT64 srv, samplers;
    UINT indices;
    D3D12_PRIMITIVE_TOPOLOGY topology;
    float w, h, blend[4];
    D3D12_RECT scissor;
  } bound_{};
  // Index buffers converted earlier, kept on the GPU's side while the game's
  // memory under them stays the same.
  std::vector<std::uint32_t> page_changed_;  // the last frame that changed each page of guest memory
  struct Indices {
    std::uint32_t built, checked, count;
    bool restart;
    D3D12_GPU_VIRTUAL_ADDRESS at;  // 0: seen once, not kept yet
  };
  std::unordered_map<TableKey<5>, Indices, TableHash> indices_;
  ComPtr<ID3D12Resource> index_pool_;
  std::uint8_t* index_pool_map_ = nullptr;
  std::uint64_t index_pool_at_ = 0;
  static constexpr std::uint64_t kIndexPool = 48u << 20;
  D3D12_GPU_DESCRIPTOR_HANDLE srv_now_{}, sampler_now_{};
  D3D12_GPU_VIRTUAL_ADDRESS vs_const_at_ = 0, ps_const_at_ = 0, state_at_ = 0;  // 0: upload again
  WosState state_now_{};
  std::uint32_t last_resolve_ = 0;
  float scale_ = std::getenv("WOS_RENDER_SCALE") ? std::clamp(float(std::atof(std::getenv("WOS_RENDER_SCALE"))), 1.0f, 3.0f) : 1.0f;
  Stats stats_;
  ComPtr<ID3D12RootSignature> present_root_;
  ComPtr<ID3DBlob> present_vs_, present_ps_;
  ComPtr<ID3D12DescriptorHeap> present_rtv_;
  std::map<DXGI_FORMAT, ComPtr<ID3D12PipelineState>> present_psos_;
};

// ---- Shader sources ---------------------------------------------------------------------------
bool ShaderDirectory::get(bool pixel, std::uint32_t id, const CapShader*, std::uint32_t, std::string& key,
                          std::vector<std::uint8_t>& dxil) {
  char name[32];
  std::snprintf(name, sizeof name, "%s_%03u", pixel ? "ps" : "vs", id);
  key = name;
  dxil = read_file(dir_ + "/" + key + ".dxil");
  return !dxil.empty();
}

std::vector<std::uint8_t> ShaderDirectory::rectlist_gs() { return read_file(dir_ + "/rectlist_gs.dxil"); }

// A cached translation's file name ends with its version: 2 can draw into
// targets larger than the game's, 3 skips the clauses whose condition does not hold,
// 4 passes only the interpolators that are read.
static const char kDxil[] = ".4.dxil";

ShaderCache::~ShaderCache() {
  {
    std::lock_guard<std::mutex> g(lock_);
    stop_ = true;
  }
  ready_.notify_all();
  for (auto& w : workers_) w.join();
}

void ShaderCache::set_translator(Translator t) {
  translator_ = std::move(t);
  if (!translator_) return;
  // What earlier runs left untranslated.
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(root_ + "/pending", ec)) {
    const std::string name = e.path().stem().string();
    if (e.path().extension() != ".bin" || name.size() < 4) continue;
    const auto text = read_file(root_ + "/pending/" + name + ".interp");
    const unsigned interp = text.empty() ? 16u : unsigned(std::atoi(std::string(text.begin(), text.end()).c_str()));
    order(name, name[0] == 'p', interp, read_file(e.path().string()));
  }
}

void ShaderCache::order(const std::string& key, bool pixel, std::uint32_t interp, std::vector<std::uint8_t> code) {
  std::lock_guard<std::mutex> g(lock_);
  if (code.empty() || !ordered_.insert(key).second) return;
  jobs_.push_back({key, pixel, interp, std::move(code)});
  if (workers_.empty())
    for (int i = 0; i < 2; ++i) workers_.emplace_back([this] { translate(); });
  ready_.notify_one();
}

void ShaderCache::translate() {
  std::unique_lock<std::mutex> g(lock_);
  for (;;) {
    ready_.wait(g, [&] { return stop_ || !jobs_.empty(); });
    if (stop_) return;
    const Job j = std::move(jobs_.front());
    jobs_.pop_front();
    g.unlock();
    const auto t0 = std::chrono::steady_clock::now();
    std::string error;
    std::vector<std::uint8_t> dxil = translator_(j.pixel, j.code, j.interp, error);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::error_code ec;
    if (dxil.empty()) {
      std::fprintf(stderr, "[shaders] %s cannot be translated: %.300s\n", j.key.c_str(), error.c_str());
    } else {
      std::fprintf(stderr, "[shaders] %s translated in %.0f ms\n", j.key.c_str(), ms);
      const std::string path = root_ + "/" + j.key + kDxil;
      if (std::FILE* f = std::fopen((path + ".tmp").c_str(), "wb")) {
        const bool whole = std::fwrite(dxil.data(), 1, dxil.size(), f) == dxil.size();
        std::fclose(f);
        if (whole) std::filesystem::rename(path + ".tmp", path, ec);
      }
      // The microcode stays, for a later version of the translation.
      std::filesystem::create_directories(root_ + "/ucode", ec);
      for (const char* ext : {".bin", ".interp"})
        std::filesystem::rename(root_ + "/pending/" + j.key + ext, root_ + "/ucode/" + j.key + ext, ec);
    }
    g.lock();
    if (!dxil.empty()) {
      done_[j.key] = std::move(dxil);
      ++translated_;
    }
  }
}

bool ShaderCache::get(bool pixel, std::uint32_t, const CapShader* shader, std::uint32_t interp, std::string& key,
                      std::vector<std::uint8_t>& dxil) {
  if (!shader || shader->code.empty()) return false;
  // Remembered per microcode: hashing it with SHA-1 and reading the file again
  // for every shader of every frame cost hundreds of ms per city frame.
  const std::uint64_t memo_key = fnv1a(shader->code.data(), shader->code.size()) ^
                                 (std::uint64_t(interp) << 1) ^ (pixel ? 1ull : 0ull);
  auto m = memo_.find(memo_key);
  if (m != memo_.end() && m->second.code == shader->code) {
    if (m->second.dxil.empty() && translated_ != m->second.asked) {
      std::lock_guard<std::mutex> g(lock_);
      m->second.asked = translated_;
      auto d = done_.find(m->second.key);
      if (d != done_.end()) m->second.dxil = d->second;
    }
    key = m->second.key;
    dxil = m->second.dxil;
    return !dxil.empty();
  }
  const char* kind = pixel ? "ps" : "vs";
  key = std::string(kind) + "_" + wos_sha1::shader_key(kind, interp, shader->code.data(), shader->code.size());
  dxil = read_file(root_ + "/" + key + kDxil);
  memo_[memo_key] = Memo{shader->code, key, dxil};
  if (!dxil.empty()) return true;
  std::error_code ec;
  if (std::filesystem::exists(root_ + "/" + key + ".failed", ec)) return false;
  const std::string pending = root_ + "/pending";
  std::filesystem::create_directories(pending, ec);
  const std::string bin = pending + "/" + key + ".bin";
  if (!std::filesystem::exists(bin, ec)) {
    if (std::FILE* f = std::fopen(bin.c_str(), "wb")) {
      std::fwrite(shader->code.data(), 1, shader->code.size(), f);
      std::fclose(f);
    }
    if (std::FILE* f = std::fopen((pending + "/" + key + ".interp").c_str(), "w")) {
      std::fprintf(f, "%u\n", interp);
      std::fclose(f);
    }
    ++pending_;
  }
  if (translator_) order(key, pixel, interp, shader->code);
  return false;
}

bool ShaderCache::by_key(const std::string& key, std::vector<std::uint8_t>& dxil) {
  dxil = read_file(root_ + "/" + key + kDxil);
  return !dxil.empty();
}

std::vector<std::uint8_t> ShaderCache::rectlist_gs() { return read_file(root_ + "/rectlist_gs.dxil"); }

// ---- D3D12Renderer ----------------------------------------------------------------------------
D3D12Renderer::D3D12Renderer(ShaderSource& shaders, bool warp) : impl_(std::make_unique<Impl>(shaders, warp)) {}
D3D12Renderer::~D3D12Renderer() = default;
ID3D12Device* D3D12Renderer::device() { return impl_->device_.Get(); }
ID3D12CommandQueue* D3D12Renderer::queue() { return impl_->queue_.Get(); }
void D3D12Renderer::frame(const Capture& cap, int passes, std::size_t stop, const std::uint8_t* live_memory) {
  impl_->frame(cap, passes, stop, live_memory);
}
const FrameStats& D3D12Renderer::stats() const { return impl_->stats_; }
unsigned D3D12Renderer::preload(const std::function<void(unsigned, unsigned)>& progress) {
  return impl_->preload(progress);
}
void D3D12Renderer::set_background(bool on) { impl_->background_ = on; }
void D3D12Renderer::wait_idle() { impl_->wait_idle(); }

bool D3D12Renderer::picture(std::uint32_t& address, std::uint32_t& width, std::uint32_t& height) const {
  auto it = impl_->resolved_.find(impl_->last_resolve_);
  if (!impl_->last_resolve_ || it == impl_->resolved_.end()) return false;
  address = it->first;
  width = it->second.px(it->second.width);
  height = it->second.px(it->second.height);
  return true;
}

std::vector<std::uint32_t> D3D12Renderer::read_resolve(std::uint32_t address, std::uint32_t& width,
                                                       std::uint32_t& height, float exposure) {
  auto it = impl_->resolved_.find(address);
  if (it == impl_->resolved_.end() || !it->second.res) return {};
  width = it->second.px(it->second.width);
  height = it->second.px(it->second.height);
  return impl_->read_rgba8(it->second, exposure);
}

std::vector<std::uint32_t> D3D12Renderer::resolve_addresses() const {
  std::vector<std::uint32_t> out;
  for (const auto& kv : impl_->resolved_) out.push_back(kv.first);
  return out;
}

bool D3D12Renderer::present(ID3D12Resource* target, DXGI_FORMAT format, D3D12_RESOURCE_STATES state, float exposure) {
  return impl_->present(target, format, state, exposure);
}

std::vector<std::uint32_t> D3D12Renderer::present_offscreen(std::uint32_t width, std::uint32_t height,
                                                            float exposure) {
  return impl_->present_offscreen(width, height, exposure);
}

const std::uint8_t* D3D12Renderer::glance(std::uint32_t width, std::uint32_t height) { return impl_->glance(width, height); }

}  // namespace wos_render
