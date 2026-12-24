// SPDX-License-Identifier: MIT
// The Direct3D 12 drawer of Xenos frames, used by the capture replay
// (wcap_replay_d3d12.cpp) and by a host that draws while the game runs.
//
// One D3D12Renderer lives as long as the host: device, pipelines, samplers and
// decoded textures carry over from frame to frame, as do the EDRAM targets and
// resolved textures (on the console they stay in EDRAM and memory). A frame is
// a Capture (replay_common.h): the registers at its start, its draws with the
// registers each one changed, the shaders it used and the guest memory blocks
// it read. Shaders come from a ShaderSource as DXIL translated ahead of time;
// a draw whose shader has no DXIL yet is skipped (and, for the cache source,
// its microcode is kept so the PC can translate it for next time).
#pragma once
#if !defined(_WIN32)
#error Windows SDK required
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>

#include "replay_common.h"

#include <cstdint>
#include <memory>
#include <string>
#include <functional>
#include <unordered_map>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

namespace wos_render {

// How the file of better textures (WOS_TEXTURES) is opened; none: fopen. An app
// sets it to reach a USB drive.
extern std::FILE* (*texture_file_open)(const std::string&);

// Where translated shaders come from.
class ShaderSource {
 public:
  virtual ~ShaderSource() = default;
  // DXIL for the capture's shader `id` of this frame, used with `interp`
  // interpolators (pixel shaders). Sets a key that names it across frames.
  // Returns false when there is no DXIL for it.
  virtual bool get(bool pixel, std::uint32_t id, const wos_replay::CapShader* shader, std::uint32_t interp,
                   std::string& key, std::vector<std::uint8_t>& dxil) = 0;
  // The geometry shader that expands rectangle lists (wos_rectlist_gs.hlsl).
  virtual std::vector<std::uint8_t> rectlist_gs() = 0;
  // The DXIL get() named `key`, for D3D12Renderer::preload().
  virtual bool by_key(const std::string&, std::vector<std::uint8_t>&) { return false; }
  // The file that lists the pipelines met so far ("": none is kept).
  virtual std::string pipeline_list() { return std::string(); }
};

// vs_NNN.dxil / ps_NNN.dxil by capture shader id (compile_capture_shaders.sh).
class ShaderDirectory : public ShaderSource {
 public:
  explicit ShaderDirectory(std::string dir) : dir_(std::move(dir)) {}
  bool get(bool pixel, std::uint32_t id, const wos_replay::CapShader*, std::uint32_t, std::string& key,
           std::vector<std::uint8_t>& dxil) override;
  std::vector<std::uint8_t> rectlist_gs() override;

 private:
  std::string dir_;
};

// The shader cache of tools/render/wos_live.py: <kind>_<sha1 of kind,
// interpolators and microcode>.dxil. A shader not in it yet is written to
// <root>/pending/<kind>_<key>.bin with its interpolator count in
// <kind>_<key>.interp, for `wos_live.py --pending` to translate on the PC.
class ShaderCache : public ShaderSource {
 public:
  explicit ShaderCache(std::string root) : root_(std::move(root)) {}
  ~ShaderCache() override;
  // Translates shaders met for the first time while the game runs, on threads of
  // their own (and those in <root>/pending now); get() gives them once ready.
  using Translator = std::function<std::vector<std::uint8_t>(bool pixel, const std::vector<std::uint8_t>& code,
                                                             std::uint32_t interp, std::string& error)>;
  void set_translator(Translator t);
  bool get(bool pixel, std::uint32_t id, const wos_replay::CapShader* shader, std::uint32_t interp,
           std::string& key, std::vector<std::uint8_t>& dxil) override;
  std::vector<std::uint8_t> rectlist_gs() override;
  bool by_key(const std::string& key, std::vector<std::uint8_t>& dxil) override;
  std::string pipeline_list() override { return root_ + "/pipelines.txt"; }
  unsigned pending() const { return pending_; }

 private:
  std::string root_;
  unsigned pending_ = 0;
  struct Memo {
    std::vector<std::uint8_t> code;  // the microcode, to rule out hash collisions
    std::string key;
    std::vector<std::uint8_t> dxil;  // empty: not translated yet
    unsigned asked = 0;              // translated_ when last looked for
  };
  std::unordered_map<std::uint64_t, Memo> memo_;
  struct Job {
    std::string key;
    bool pixel;
    std::uint32_t interp;
    std::vector<std::uint8_t> code;
  };
  void order(const std::string& key, bool pixel, std::uint32_t interp, std::vector<std::uint8_t> code);
  void translate();
  Translator translator_;
  std::mutex lock_;
  std::condition_variable ready_;
  std::deque<Job> jobs_;
  std::set<std::string> ordered_;
  std::map<std::string, std::vector<std::uint8_t>> done_;
  std::atomic<unsigned> translated_{0};
  std::vector<std::thread> workers_;
  bool stop_ = false;
};

struct FrameStats {
  unsigned drawn = 0, resolves = 0, skipped_points = 0, skipped_other = 0, missing_shader = 0, textures = 0,
           texture_fallbacks = 0, blocks = 0;
  std::uint64_t block_bytes = 0;
  // Where the frame's time went, in milliseconds. CPU side; ms_gpu is the time
  // spent waiting for the GPU, ms_gpu_busy how long the GPU itself took for the
  // last frame it finished (timestamps).
  double ms_upload = 0, ms_textures = 0, ms_draws = 0, ms_gpu = 0, ms_gpu_busy = 0;
  unsigned new_pipelines = 0;  // ordered this frame (background mode)
  unsigned decoded = 0;  // textures decoded on the CPU this frame
};

class D3D12Renderer {
 public:
  // warp: Microsoft's software rasterizer instead of the GPU (CI, machines
  // without Direct3D 12 hardware).
  D3D12Renderer(ShaderSource& shaders, bool warp);
  ~D3D12Renderer();
  D3D12Renderer(const D3D12Renderer&) = delete;
  D3D12Renderer& operator=(const D3D12Renderer&) = delete;

  ID3D12Device* device();
  ID3D12CommandQueue* queue();

  // on: pipelines met for the first time are made on other threads, and their
  // draws are left out until then if that takes long (a live game). off: every
  // draw waits for its pipeline (a replay).
  void set_background(bool on);

  // Creates, on all processor threads, the pipelines earlier runs met (the
  // shader source's pipeline list), so that they do not stop the game at first
  // sight. progress(done, total) is called now and then. Returns how many.
  unsigned preload(const std::function<void(unsigned, unsigned)>& progress = {});

  // Draws one frame. Returns with the GPU still at it (the next frame() waits
  // when two are under way); wait_idle() waits. passes > 1 draws it again with the
  // textures the first pass resolved (a capture read on its own); stop limits
  // the draws. live_memory: guest physical memory (512 MB) read where the frame
  // holds no block, for a host whose frames leave out unchanged pages
  // (wos_frames.h); without it such reads give zeros.
  void frame(const wos_replay::Capture& cap, int passes = 1, std::size_t stop = ~std::size_t(0),
             const std::uint8_t* live_memory = nullptr);
  const FrameStats& stats() const;
  void wait_idle();

  // The frame's picture: the last colour resolve. False when it had none.
  bool picture(std::uint32_t& address, std::uint32_t& width, std::uint32_t& height) const;
  // A resolve read back as RGBA8 (HDR formats scaled by exposure, then clamped).
  std::vector<std::uint32_t> read_resolve(std::uint32_t address, std::uint32_t& width, std::uint32_t& height,
                                          float exposure = 1.0f);
  std::vector<std::uint32_t> resolve_addresses() const;

  // Draws the frame's picture scaled to fill `target` (e.g. a swap chain
  // buffer, now in `state`, which it is left in), keeping the picture's shape,
  // without waiting for the GPU. False when there is no picture.
  bool present(ID3D12Resource* target, DXGI_FORMAT format, D3D12_RESOURCE_STATES state, float exposure = 1.0f);

  // present() into an RGBA8 texture of this size, read back (tests, offscreen hosts).
  std::vector<std::uint32_t> present_offscreen(std::uint32_t width, std::uint32_t height, float exposure = 1.0f);

  // For a test tool that looks on, after present(): the picture at this size, never
  // waiting for the GPU. Starts a copy when none is under way; gives the RGBA8 rows of
  // the last one once it is done, and null otherwise.
  const std::uint8_t* glance(std::uint32_t width, std::uint32_t height);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace wos_render
