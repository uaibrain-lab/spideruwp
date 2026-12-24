// SPDX-License-Identifier: MIT
// Better textures in the place of the game's: one file (scripts/texture_pack.py)
// that holds them by the content of the texture each one replaces. The game's own
// is shown at once; a thread reads the better one from disk and fills it into
// memory the GPU copies from, and a later frame puts it in place. What is not in
// use any more goes once the pack takes more than its share of memory.
//
// The file: "WTEX0001", u32 count, u32 zero, then per texture (sorted by hash)
// u64 hash, u64 offset, u32 bytes, width, height, DXGI format, mips, zero; the
// data are the mips one after another, rows of blocks without padding.
#pragma once
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace wos_render {

// Names a texture by what it holds: its format, its size and the blocks of its
// largest level. It is written to files: never change it.
inline std::uint64_t texture_name(std::uint32_t format, std::uint32_t w, std::uint32_t h, const std::uint8_t* p, std::size_t n) {
  constexpr std::uint64_t kA = 0xBF58476D1CE4E5B9ull, kB = 0x94D049BB133111EBull;
  std::uint64_t l[4] = {0x9E3779B97F4A7C15ull ^ n, 0x632BE59BD9B4E019ull ^ w, 0x8CB92BA72F3D8DD7ull ^ h,
                        0xD6E8FEB86659FD93ull ^ format};
  for (std::size_t i = 0; i < n; i += 32) {
    std::uint64_t v[4] = {};
    std::memcpy(v, p + i, std::min<std::size_t>(32, n - i));
    for (int k = 0; k < 4; ++k) l[k] = (l[k] ^ v[k] * kA) * kB, l[k] ^= l[k] >> 29;
  }
  std::uint64_t out = 0;
  for (const std::uint64_t x : l) out = (out ^ x) * kB, out ^= out >> 31;
  return out;
}

// <dir>/<name>.dds, unless it is there: the largest level of a DXT1, 3 or 5
// texture (`format`: the console's 18, 19 or 20).
inline void write_dds(const std::string& dir, std::uint64_t name, std::uint32_t format, std::uint32_t w, std::uint32_t h,
                      const std::vector<std::uint8_t>& blocks) {
  char file[64];
  std::snprintf(file, sizeof file, "/%016llx.dds", (unsigned long long)name);
  const std::string path = dir + file;
  if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES) return;
  std::uint32_t head[32] = {0x20534444u, 124, 0x81007u, h, w, std::uint32_t(blocks.size())};
  head[7] = 1;
  head[19] = 32;
  head[20] = 4;
  head[21] = format == 18 ? 0x31545844u : format == 19 ? 0x33545844u : 0x35545844u;
  head[27] = 0x1000u;
  if (std::FILE* f = std::fopen(path.c_str(), "wb")) {
    std::fwrite(head, 1, sizeof head, f);
    std::fwrite(blocks.data(), 1, blocks.size(), f);
    std::fclose(f);
  }
}

class TexturePack {
 public:
  struct Entry {
    std::uint64_t hash, offset;
    std::uint32_t bytes, width, height, format, mips, zero;
  };
  static_assert(sizeof(Entry) == 40);
  struct Loaded {
    Microsoft::WRL::ComPtr<ID3D12Resource> texture, upload;  // upload: until its copy is recorded
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> levels;
    Entry entry{};
    std::uint64_t memory = 0;
    std::uint32_t used = 0;  // the last frame that looked for it
    bool ready = false, failed = false;
  };

  ~TexturePack() {
    {
      std::lock_guard<std::mutex> l(lock_);
      stop_ = true;
    }
    work_.notify_all();
    if (thread_.joinable()) thread_.join();
    if (file_) std::fclose(file_);
  }

  // Takes the file over. `budget`: bytes of GPU memory.
  bool open(ID3D12Device* device, std::FILE* file, std::uint64_t budget) {
    if (!file) return false;
    char magic[8];
    std::uint32_t head[2] = {};
    std::vector<Entry> list;
    bool ok = std::fread(magic, 1, 8, file) == 8 && !std::memcmp(magic, "WTEX0001", 8) && std::fread(head, 4, 2, file) == 2 &&
              head[0] && head[0] < 1000000u;
    if (ok) {
      list.resize(head[0]);
      ok = std::fread(list.data(), sizeof(Entry), list.size(), file) == list.size();
    }
    if (!ok) {
      std::fclose(file);
      return false;
    }
    for (const Entry& e : list)
      if (e.bytes && e.bytes <= 64u << 20 && e.width && e.height && e.width <= 8192 && e.height <= 8192 && e.mips && e.mips <= 14)
        index_[e.hash] = e;
    device_ = device;
    file_ = file;
    budget_ = budget;
    thread_ = std::thread([this] { read(); });
    return true;
  }
  bool active() const { return file_ != nullptr; }
  std::size_t size() const { return index_.size(); }
  std::uint64_t memory() const { return memory_; }
  bool has(std::uint64_t hash) const { return index_.count(hash) != 0; }

  // The better texture, once it is in memory; the first call has it read.
  Loaded* find(std::uint64_t hash, std::uint32_t frame) {
    const auto e = index_.find(hash);
    if (e == index_.end()) return nullptr;
    auto it = loaded_.find(hash);
    if (it == loaded_.end()) {
      if (memory_ >= budget_) return nullptr;  // full of what is in use: the game's own stay
      it = loaded_.emplace(hash, Loaded{}).first;
      it->second.entry = e->second;
      it->second.used = frame;
      {
        std::lock_guard<std::mutex> l(lock_);
        jobs_.push_back(e->second);
      }
      work_.notify_one();
    }
    it->second.used = frame;
    return it->second.ready ? &it->second : nullptr;
  }

  // What was read since the last call, up to `bytes` (at least one): `take`
  // records its copy. Then lets go of what was not used for longest.
  template <class Take, class Release>
  void collect(std::uint32_t frame, std::uint64_t bytes, Take take, Release release) {
    for (std::uint64_t done = 0; done < bytes;) {
      Loaded l;
      {
        std::lock_guard<std::mutex> g(lock_);
        if (done_.empty()) break;
        l = std::move(done_.front());
        done_.pop_front();
      }
      const auto it = loaded_.find(l.entry.hash);
      if (it == loaded_.end()) continue;
      l.used = it->second.used;
      if (l.failed) {  // never asked for again
        it->second.failed = true;
        continue;
      }
      l.ready = true;
      it->second = std::move(l);
      memory_ += it->second.memory;
      done += it->second.entry.bytes;
      take(it->second);
    }
    while (memory_ > budget_) {
      auto oldest = loaded_.end();
      for (auto it = loaded_.begin(); it != loaded_.end(); ++it) {
        if (!it->second.ready || it->second.used + 4 > frame) continue;
        ID3D12Resource* r = it->second.texture.Get();
        r->AddRef();
        if (r->Release() > 1) continue;  // a texture of the renderer still shows it
        if (oldest == loaded_.end() || it->second.used < oldest->second.used) oldest = it;
      }
      if (oldest == loaded_.end()) break;
      memory_ -= oldest->second.memory;
      release(oldest->second.texture);
      loaded_.erase(oldest);
    }
  }

 private:
  void read() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    std::vector<std::uint8_t> bytes;
    for (;;) {
      Loaded l;
      {
        std::unique_lock<std::mutex> g(lock_);
        work_.wait(g, [this] { return stop_ || !jobs_.empty(); });
        if (stop_) return;
        l.entry = jobs_.front();
        jobs_.pop_front();
      }
      l.failed = !load(l, bytes);
      std::lock_guard<std::mutex> g(lock_);
      done_.push_back(std::move(l));
    }
  }
  bool load(Loaded& l, std::vector<std::uint8_t>& bytes) {
    const Entry& e = l.entry;
    bytes.resize(e.bytes);
    if (_fseeki64(file_, (long long)e.offset, SEEK_SET) || std::fread(bytes.data(), 1, e.bytes, file_) != e.bytes) return false;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = e.width;
    rd.Height = e.height;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = UINT16(e.mips);
    rd.Format = DXGI_FORMAT(e.format);
    rd.SampleDesc.Count = 1;
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                IID_PPV_ARGS(&l.texture))))
      return false;
    l.memory = device_->GetResourceAllocationInfo(0, 1, &rd).SizeInBytes;
    l.levels.resize(e.mips);
    std::vector<UINT> rows(e.mips);
    std::vector<UINT64> row(e.mips);
    UINT64 total = 0;
    device_->GetCopyableFootprints(&rd, 0, e.mips, 0, l.levels.data(), rows.data(), row.data(), &total);
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = total;
    bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                IID_PPV_ARGS(&l.upload))))
      return false;
    std::uint8_t* to = nullptr;
    if (FAILED(l.upload->Map(0, nullptr, reinterpret_cast<void**>(&to)))) return false;
    std::size_t at = 0;
    bool ok = true;
    for (std::uint32_t m = 0; m < e.mips && ok; ++m)
      for (UINT y = 0; y < rows[m]; ++y, at += std::size_t(row[m])) {
        if (at + row[m] > bytes.size()) {
          ok = false;
          break;
        }
        std::memcpy(to + l.levels[m].Offset + std::size_t(y) * l.levels[m].Footprint.RowPitch, &bytes[at], std::size_t(row[m]));
      }
    l.upload->Unmap(0, nullptr);
    return ok;
  }

  Microsoft::WRL::ComPtr<ID3D12Device> device_;
  std::FILE* file_ = nullptr;  // the thread's, once it runs
  std::uint64_t budget_ = 0, memory_ = 0;
  std::unordered_map<std::uint64_t, Entry> index_;
  std::unordered_map<std::uint64_t, Loaded> loaded_;
  std::thread thread_;
  std::mutex lock_;
  std::condition_variable work_;
  std::deque<Entry> jobs_;
  std::deque<Loaded> done_;
  bool stop_ = false;
};

}  // namespace wos_render
