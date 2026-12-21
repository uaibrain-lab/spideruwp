// SPDX-License-Identifier: MIT
// wcap_replay: draws a WCAP1 frame capture (tools/boot_probe/wcap.h) with Vulkan
// and writes the frame's last resolve (the picture the game presents) as a PNG.
//
//   wcap_replay capture.wcap shader_dir out.png [--dump dir]
//
// shader_dir holds vs_NNN.spv / ps_NNN.spv (capture shader ids, made by
// tools/render/compile_capture_shaders.sh) and rectlist_gs.spv.
//
// This is the test bed of the Xenos -> host GPU translation: the same HLSL,
// bindings and state rules are meant for the D3D12 backend of the Xbox host.
// What it models today:
//   - EDRAM as host render targets keyed by EDRAM base, surface pitch and format
//     (no MSAA, no aliasing between formats); predicated screen tiles are drawn
//     into one full-size target;
//   - resolves (RB_MODECONTROL copy) as blits into textures keyed by the copy
//     destination address, plus colour/depth clears;
//   - quad lists (split into triangles) and rectangle lists (geometry shader);
//   - viewport (PA_CL_VPORT_*, PA_CL_VTE_CNTL) folded into the vertex shader;
//   - blend, colour mask, depth test and write, alpha test;
//   - 2D textures from guest memory (formats xenos_texture.h decodes) or from
//     earlier resolves.
// Not yet: point sprites, stencil, MSAA, gamma, 1D/3D/cube textures, mips,
// depth resolves, mid-frame memory changes (the last write of each block wins).
#include <vulkan/vulkan.h>

#include "../boot_probe/xenos_texture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

namespace {

#define VK(x)                                                                    \
  do {                                                                           \
    const VkResult r_ = (x);                                                     \
    if (r_ != VK_SUCCESS) {                                                      \
      std::fprintf(stderr, "%s failed: %d (line %d)\n", #x, int(r_), __LINE__); \
      std::exit(1);                                                              \
    }                                                                            \
  } while (0)

constexpr std::uint32_t kMemorySize = 512u << 20;
constexpr std::uint32_t kRegCount = 0x10000;

// Registers (Xenos register file indices).
enum : std::uint32_t {
  RB_SURFACE_INFO = 0x2000, RB_COLOR_INFO = 0x2001, RB_DEPTH_INFO = 0x2002, RB_COLOR1_INFO = 0x2003,
  PA_SC_SCREEN_SCISSOR_TL = 0x200E, PA_SC_SCREEN_SCISSOR_BR = 0x200F,
  PA_SC_WINDOW_OFFSET = 0x2080, PA_SC_WINDOW_SCISSOR_TL = 0x2081, PA_SC_WINDOW_SCISSOR_BR = 0x2082,
  VGT_INDX_OFFSET = 0x2102, VGT_MULTI_PRIM_IB_RESET_INDX = 0x2103, RB_COLOR_MASK = 0x2104,
  RB_BLEND_RED = 0x2105, RB_ALPHA_REF = 0x210E, PA_CL_VPORT_XSCALE = 0x210F,
  RB_DEPTHCONTROL = 0x2200, RB_BLENDCONTROL0 = 0x2201, RB_COLORCONTROL = 0x2202,
  PA_SU_SC_MODE_CNTL = 0x2205, PA_CL_VTE_CNTL = 0x2206, RB_MODECONTROL = 0x2208,
  RB_COPY_CONTROL = 0x2318, RB_COPY_DEST_BASE = 0x2319, RB_COPY_DEST_PITCH = 0x231A,
  RB_COPY_DEST_INFO = 0x231B, RB_DEPTH_CLEAR = 0x231D, RB_COLOR_CLEAR = 0x231E,
  ALU_CONSTANTS = 0x4000, FETCH_CONSTANTS = 0x4800, BOOL_CONSTANTS = 0x4900, LOOP_CONSTANTS = 0x4908,
};

float as_float(std::uint32_t v) {
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}

std::uint32_t gpu_swap(std::uint32_t v, std::uint32_t endian) {
  switch (endian & 3u) {
    case 1: return ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);
    case 2: return __builtin_bswap32(v);
    case 3: return (v << 16) | (v >> 16);
    default: return v;
  }
}

// ---- Capture ------------------------------------------------------------------
struct Draw {
  std::uint32_t initiator = 0, index_base = 0, index_size = 0, immediate = 0;
  std::uint32_t vs = 0, ps = 0, vs_start = 0, ps_start = 0;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> changes;
};

struct Capture {
  std::uint32_t frame = 0, front = 0;
  std::vector<std::uint32_t> regs0;
  std::vector<std::uint8_t> memory;  // guest physical memory as the frame left it
  std::vector<Draw> draws;
};

bool load_capture(const char* path, Capture& cap) {
  std::FILE* f = std::fopen(path, "rb");
  if (!f) return false;
  std::fseek(f, 0, SEEK_END);
  std::vector<std::uint8_t> d(std::size_t(std::ftell(f)));
  std::fseek(f, 0, SEEK_SET);
  const bool ok = std::fread(d.data(), 1, d.size(), f) == d.size();
  std::fclose(f);
  if (!ok || d.size() < 16 || std::memcmp(d.data(), "WCAP", 4) != 0) return false;
  auto u32 = [&](std::size_t at) {
    std::uint32_t v;
    std::memcpy(&v, &d[at], 4);
    return v;
  };
  cap.frame = u32(8);
  cap.front = u32(12);
  cap.memory.assign(kMemorySize, 0);
  std::size_t at = 16;
  while (at + 8 <= d.size()) {
    const std::uint32_t tag = u32(at), n = u32(at + 4);
    const std::size_t body = at + 8;
    at = body + n;
    if (at > d.size()) return false;
    if (std::memcmp(&tag, "REGS", 4) == 0) {
      cap.regs0.resize(kRegCount);
      std::memcpy(cap.regs0.data(), &d[body], kRegCount * 4);
    } else if (std::memcmp(&tag, "MEM ", 4) == 0) {
      const std::uint32_t addr = u32(body) & 0x1FFFFFFFu, size = u32(body + 4);
      if (std::uint64_t(addr) + size <= kMemorySize) std::memcpy(&cap.memory[addr], &d[body + 8], size);
    } else if (std::memcmp(&tag, "DRAW", 4) == 0) {
      Draw dr;
      dr.initiator = u32(body);
      dr.index_base = u32(body + 4);
      dr.index_size = u32(body + 8);
      dr.immediate = u32(body + 12);
      dr.vs = u32(body + 16);
      dr.ps = u32(body + 20);
      dr.vs_start = u32(body + 24);
      dr.ps_start = u32(body + 28);
      const std::uint32_t count = u32(body + 32);
      for (std::uint32_t i = 0; i < count; ++i) dr.changes.emplace_back(u32(body + 36 + 8 * i), u32(body + 40 + 8 * i));
      cap.draws.push_back(std::move(dr));
    } else if (std::memcmp(&tag, "END ", 4) == 0) {
      break;
    }
  }
  return cap.regs0.size() == kRegCount;
}

std::vector<std::uint8_t> read_file(const std::string& path) {
  std::vector<std::uint8_t> v;
  std::FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return v;
  std::fseek(f, 0, SEEK_END);
  v.resize(std::size_t(std::ftell(f)));
  std::fseek(f, 0, SEEK_SET);
  if (std::fread(v.data(), 1, v.size(), f) != v.size()) v.clear();
  std::fclose(f);
  return v;
}

// ---- Vulkan helpers -------------------------------------------------------------
struct Buffer {
  VkBuffer buffer = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  void* map = nullptr;
  VkDeviceSize size = 0;
};

struct Image {
  VkImage image = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
  std::uint32_t width = 0, height = 0;
};

struct Gpu {
  VkInstance instance = VK_NULL_HANDLE;
  VkPhysicalDevice phys = VK_NULL_HANDLE;
  VkDevice device = VK_NULL_HANDLE;
  VkQueue queue = VK_NULL_HANDLE;
  std::uint32_t family = 0;
  VkPhysicalDeviceMemoryProperties mem{};
  VkPhysicalDeviceLimits limits{};
  VkCommandPool pool = VK_NULL_HANDLE;
  VkCommandBuffer cmd = VK_NULL_HANDLE;

  void init() {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "wcap_replay";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    VK(vkCreateInstance(&ici, nullptr, &instance));
    std::uint32_t n = 0;
    VK(vkEnumeratePhysicalDevices(instance, &n, nullptr));
    if (!n) {
      std::fprintf(stderr, "no Vulkan device\n");
      std::exit(1);
    }
    std::vector<VkPhysicalDevice> devs(n);
    VK(vkEnumeratePhysicalDevices(instance, &n, devs.data()));
    phys = devs[0];
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(phys, &props);
    limits = props.limits;
    std::fprintf(stderr, "[replay] device %s\n", props.deviceName);
    vkGetPhysicalDeviceMemoryProperties(phys, &mem);
    std::uint32_t qn = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &qn, nullptr);
    std::vector<VkQueueFamilyProperties> qf(qn);
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &qn, qf.data());
    for (std::uint32_t i = 0; i < qn; ++i)
      if (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
        family = i;
        break;
      }
    const float prio = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    f13.dynamicRendering = VK_TRUE;
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f2.pNext = &f13;
    f2.features.geometryShader = VK_TRUE;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &f2;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    VK(vkCreateDevice(phys, &dci, nullptr, &device));
    vkGetDeviceQueue(device, family, 0, &queue);
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.queueFamilyIndex = family;
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VK(vkCreateCommandPool(device, &pci, nullptr, &pool));
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = pool;
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    VK(vkAllocateCommandBuffers(device, &cai, &cmd));
  }

  std::uint32_t memory_type(std::uint32_t bits, VkMemoryPropertyFlags want) const {
    for (std::uint32_t i = 0; i < mem.memoryTypeCount; ++i)
      if ((bits & (1u << i)) && (mem.memoryTypes[i].propertyFlags & want) == want) return i;
    std::fprintf(stderr, "no memory type\n");
    std::exit(1);
  }

  Buffer buffer(VkDeviceSize size, VkBufferUsageFlags usage) {
    Buffer b;
    b.size = size;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = size;
    bci.usage = usage;
    VK(vkCreateBuffer(device, &bci, nullptr, &b.buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, b.buffer, &req);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex =
        memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK(vkAllocateMemory(device, &mai, nullptr, &b.memory));
    VK(vkBindBufferMemory(device, b.buffer, b.memory, 0));
    VK(vkMapMemory(device, b.memory, 0, VK_WHOLE_SIZE, 0, &b.map));
    return b;
  }

  // Images live in VK_IMAGE_LAYOUT_GENERAL from creation on (transitioned in cmd).
  Image image(VkImageType type, VkImageViewType view_type, std::uint32_t w, std::uint32_t h, std::uint32_t layers,
              VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect) {
    Image im;
    im.format = format;
    im.aspect = aspect;
    im.width = w;
    im.height = h;
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = type;
    ici.format = format;
    ici.extent = {w, h, 1};
    ici.mipLevels = 1;
    ici.arrayLayers = layers;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = usage;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (view_type == VK_IMAGE_VIEW_TYPE_CUBE) ici.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    VK(vkCreateImage(device, &ici, nullptr, &im.image));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device, im.image, &req);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = memory_type(req.memoryTypeBits, 0);
    VK(vkAllocateMemory(device, &mai, nullptr, &im.memory));
    VK(vkBindImageMemory(device, im.image, im.memory, 0));
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = im.image;
    vci.viewType = view_type;
    vci.format = format;
    vci.subresourceRange = {aspect, 0, 1, 0, layers};
    VK(vkCreateImageView(device, &vci, nullptr, &im.view));
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = 0;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = im.image;
    b.subresourceRange = {aspect, 0, 1, 0, layers};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr,
                         0, nullptr, 1, &b);
    return im;
  }

  void barrier() {
    VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    m.srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    m.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &m, 0,
                         nullptr, 0, nullptr);
  }

  VkShaderModule shader(const std::vector<std::uint8_t>& spv) {
    VkShaderModuleCreateInfo sci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    sci.codeSize = spv.size();
    sci.pCode = reinterpret_cast<const std::uint32_t*>(spv.data());
    VkShaderModule m;
    VK(vkCreateShaderModule(device, &sci, nullptr, &m));
    return m;
  }
};

// Host format of a Xenos colour render target (RB_COLOR_INFO bits 19:16).
// EDRAM formats that store the same bits: a frame can draw a target as one and
// keep drawing or resolve it as the other (the scene is drawn as 2_10_10_10_FLOAT
// _AS_16_16_16_16 and its transparent passes as 2_10_10_10_FLOAT).
std::int32_t sign15(std::uint32_t v) { return (v & 0x4000u) ? std::int32_t(v) - 0x8000 : std::int32_t(v); }

std::uint32_t edram_format(std::uint32_t fmt) {
  switch (fmt) {
    case 1: return 0;   // 8_8_8_8_GAMMA
    case 10: return 2;  // 2_10_10_10_AS_10_10_10_10
    case 12: return 3;  // 2_10_10_10_FLOAT_AS_16_16_16_16
    default: return fmt;
  }
}

VkFormat color_format(std::uint32_t fmt) {
  switch (fmt) {
    case 0: case 1: return VK_FORMAT_R8G8B8A8_UNORM;              // 8_8_8_8 (and gamma)
    case 2: case 10: return VK_FORMAT_A2B10G10R10_UNORM_PACK32;   // 2_10_10_10
    case 14: return VK_FORMAT_R32_SFLOAT;
    case 15: return VK_FORMAT_R32G32_SFLOAT;
    case 4: case 6: return VK_FORMAT_R16G16_SFLOAT;
    default: return VK_FORMAT_R16G16B16A16_SFLOAT;                // float and 16-bit formats
  }
}

VkBlendFactor blend_factor(std::uint32_t f) {
  switch (f) {
    case 0: return VK_BLEND_FACTOR_ZERO;
    case 1: return VK_BLEND_FACTOR_ONE;
    case 4: return VK_BLEND_FACTOR_SRC_COLOR;
    case 5: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 6: return VK_BLEND_FACTOR_SRC_ALPHA;
    case 7: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 8: return VK_BLEND_FACTOR_DST_COLOR;
    case 9: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case 10: return VK_BLEND_FACTOR_DST_ALPHA;
    case 11: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 12: return VK_BLEND_FACTOR_CONSTANT_COLOR;
    case 13: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    case 14: return VK_BLEND_FACTOR_CONSTANT_ALPHA;
    case 15: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
    case 16: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    default: return VK_BLEND_FACTOR_ONE;
  }
}

VkBlendOp blend_op(std::uint32_t f) {
  switch (f) {
    case 1: return VK_BLEND_OP_SUBTRACT;
    case 2: return VK_BLEND_OP_MIN;
    case 3: return VK_BLEND_OP_MAX;
    case 4: return VK_BLEND_OP_REVERSE_SUBTRACT;
    default: return VK_BLEND_OP_ADD;
  }
}

VkSamplerAddressMode address_mode(std::uint32_t clamp) {
  switch (clamp) {
    case 0: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    case 1: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case 6: case 7: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    default: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  }
}

// Mirrors WosState in wos_xenos_common.hlsli.
struct WosState {
  std::uint32_t fetch[192];
  std::int32_t loops[32][4];
  std::uint32_t bools[8];
  float half_pixel[2];
  float alpha_threshold;
  std::uint32_t spec;
  float vertex_index_offset;
  std::uint32_t pad[3];
  float pos_scale[4];
  float pos_offset[4];
};
static_assert(sizeof(WosState) == 1376, "WosState layout");

struct Stats {
  unsigned drawn = 0, resolves = 0, skipped_points = 0, skipped_other = 0, missing_shader = 0, textures = 0,
           texture_fallbacks = 0;
};

class Replay {
 public:
  Replay(Capture& cap, std::string shader_dir) : cap_(cap), shader_dir_(std::move(shader_dir)) {}

  int run(const char* out_png, const char* dump_dir, std::size_t stop) {
    gpu_.init();
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(gpu_.cmd, &bi));
    setup();
    plan_heights();
    // The frame is drawn twice: textures that a frame reads before resolving
    // them (last frame's luminance, reflections) then hold this frame's values
    // instead of memory the probe never wrote.
    const int passes = std::getenv("WOS_REPLAY_ONE_PASS") ? 1 : 2;
    for (int pass = 0; pass < passes; ++pass) {
      std::vector<std::uint32_t> regs = cap_.regs0;
      for (std::size_t i = 0; i < cap_.draws.size() && i < stop; ++i) {
        const Draw& d = cap_.draws[i];
        for (const auto& c : d.changes) regs[c.first] = c.second;
        draw(d, regs);
      }
      end_rendering();
      gpu_.barrier();
      if (pass + 1 < passes) {  // count the last pass, but keep the textures decoded in the first
        const unsigned textures = stats_.textures, fallbacks = stats_.texture_fallbacks;
        stats_ = Stats{};
        stats_.textures = textures;
        stats_.texture_fallbacks = fallbacks;
      }
    }
    end_rendering();
    gpu_.barrier();
    // Read back the last resolve, the picture of this frame.
    Image* final_image = last_resolve_ ? &resolved_[last_resolve_] : nullptr;
    std::vector<std::pair<std::uint32_t, Buffer>> reads;
    for (auto& kv : resolved_) {
      if (!dump_dir && &kv.second != final_image) continue;
      reads.emplace_back(kv.first, readback(kv.second));
    }
    // With --dump, the colour render targets as the replay left them too.
    std::vector<std::pair<std::string, std::pair<Image*, Buffer>>> target_reads;
    if (dump_dir)
      for (auto& kv : targets_) {
        if (std::get<0>(kv.first) != 0) continue;
        char name[96];
        std::snprintf(name, sizeof name, "target_edram%03X_pitch%u_fmt%u", std::get<1>(kv.first),
                      std::get<2>(kv.first), std::get<3>(kv.first));
        target_reads.push_back({name, {&kv.second, readback(kv.second)}});
      }
    VK(vkEndCommandBuffer(gpu_.cmd));
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &gpu_.cmd;
    VK(vkQueueSubmit(gpu_.queue, 1, &si, VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(gpu_.queue));
    std::fprintf(stderr,
                 "[replay] frame %u: %u draws drawn, %u resolves, skipped %u point lists and %u others, "
                 "%u without shaders; %u textures (%u fallbacks)\n",
                 cap_.frame, stats_.drawn, stats_.resolves, stats_.skipped_points, stats_.skipped_other,
                 stats_.missing_shader, stats_.textures, stats_.texture_fallbacks);
    int rc = 1;
    for (auto& r : reads) {
      Image& im = resolved_[r.first];
      const auto px = to_rgba8(im, r.second);
      if (&im == final_image) {
        if (xenos::write_png(out_png, px, im.width, im.height)) {
          std::fprintf(stderr, "[replay] wrote %s (%ux%u, resolve to 0x%08X)\n", out_png, im.width, im.height,
                       r.first);
          rc = 0;
        }
      }
      if (dump_dir) {
        char name[512];
        std::snprintf(name, sizeof name, "%s/resolve_%08X_%ux%u.png", dump_dir, r.first, im.width, im.height);
        xenos::write_png(name, px, im.width, im.height);
      }
    }
    for (auto& t : target_reads) {
      const auto px = to_rgba8(*t.second.first, t.second.second);
      char name[512];
      std::snprintf(name, sizeof name, "%s/%s.png", dump_dir, t.first.c_str());
      xenos::write_png(name, px, t.second.first->width, t.second.first->height);
    }
    if (!final_image) std::fprintf(stderr, "[replay] the frame has no resolve\n");
    return rc;
  }

 private:
  // ---- Fixed objects ------------------------------------------------------------
  void setup() {
    shared_ = gpu_.buffer(kMemorySize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    std::memcpy(shared_.map, cap_.memory.data(), kMemorySize);
    uniforms_ = gpu_.buffer(64u << 20, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    indices_ = gpu_.buffer(64u << 20, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    const VkImageUsageFlags tex = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    dummy1d_ = gpu_.image(VK_IMAGE_TYPE_1D, VK_IMAGE_VIEW_TYPE_1D, 1, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, tex,
                          VK_IMAGE_ASPECT_COLOR_BIT);
    dummy2d_ = gpu_.image(VK_IMAGE_TYPE_2D, VK_IMAGE_VIEW_TYPE_2D, 1, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, tex,
                          VK_IMAGE_ASPECT_COLOR_BIT);
    dummy3d_ = gpu_.image(VK_IMAGE_TYPE_3D, VK_IMAGE_VIEW_TYPE_3D, 1, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, tex,
                          VK_IMAGE_ASPECT_COLOR_BIT);
    dummycube_ = gpu_.image(VK_IMAGE_TYPE_2D, VK_IMAGE_VIEW_TYPE_CUBE, 1, 1, 6, VK_FORMAT_R8G8B8A8_UNORM, tex,
                            VK_IMAGE_ASPECT_COLOR_BIT);
    const VkClearColorValue grey{{0.5f, 0.5f, 0.5f, 1.0f}};
    for (Image* im : {&dummy1d_, &dummy2d_, &dummy3d_, &dummycube_}) {
      const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, im == &dummycube_ ? 6u : 1u};
      vkCmdClearColorImage(gpu_.cmd, im->image, VK_IMAGE_LAYOUT_GENERAL, &grey, 1, &r);
    }
    gpu_.barrier();

    const VkShaderStageFlags all = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_GEOMETRY_BIT |
                                   VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDescriptorSetLayoutBinding b[] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, all, nullptr},
        {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, all, nullptr},
        {3, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 32, all, nullptr},
        {4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 32, all, nullptr},
        {5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 32, all, nullptr},
        {6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 32, all, nullptr},
        {7, VK_DESCRIPTOR_TYPE_SAMPLER, 32, all, nullptr},
        {8, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
    };
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.bindingCount = 9;
    lci.pBindings = b;
    VK(vkCreateDescriptorSetLayout(gpu_.device, &lci, nullptr, &set_layout_));
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &set_layout_;
    VK(vkCreatePipelineLayout(gpu_.device, &pli, nullptr, &layout_));
    const std::uint32_t sets = 2 * std::uint32_t(cap_.draws.size()) + 16;
    const VkDescriptorPoolSize sizes[] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 3 * sets},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, sets},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 128 * sets},
        {VK_DESCRIPTOR_TYPE_SAMPLER, 32 * sets},
    };
    VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.maxSets = sets;
    dpi.poolSizeCount = 4;
    dpi.pPoolSizes = sizes;
    VK(vkCreateDescriptorPool(gpu_.device, &dpi, nullptr, &descriptor_pool_));
    const auto gs = read_file(shader_dir_ + "/rectlist_gs.spv");
    if (!gs.empty()) rect_gs_ = gpu_.shader(gs);
    if (const char* dbg = std::getenv("WOS_REPLAY_DEBUG_PS")) {  // flat pixel shader, no depth test
      const auto ps = read_file(dbg);
      if (!ps.empty()) debug_ps_ = gpu_.shader(ps);
    }
  }

  // ---- Render targets ---------------------------------------------------------------
  // Screen tiles draw the same targets with different scissors; the replay keeps
  // one full-size target, so size each target for the lowest row any draw of the
  // frame reaches (scissor or viewport).
  void plan_heights() {
    std::vector<std::uint32_t> r = cap_.regs0;
    for (const Draw& d : cap_.draws) {
      for (const auto& c : d.changes) r[c.first] = c.second;
      const std::uint32_t pitch = r[RB_SURFACE_INFO] & 0x3FFFu;
      if (!pitch) continue;
      std::uint32_t bottom = (r[PA_SC_WINDOW_SCISSOR_BR] >> 16) & 0x7FFFu;
      const std::uint32_t screen = (r[PA_SC_SCREEN_SCISSOR_BR] >> 16) & 0x7FFFu;
      if (screen) bottom = std::min(bottom, screen);
      if (r[PA_CL_VTE_CNTL] & 12u) {
        const float ys = std::fabs(as_float(r[PA_CL_VPORT_XSCALE + 2])), yo = as_float(r[PA_CL_VPORT_XSCALE + 3]);
        if (std::isfinite(ys) && std::isfinite(yo)) bottom = std::max(bottom, std::uint32_t(std::max(0.0f, ys + yo)));
      }
      bottom = std::clamp(bottom, 16u, 2048u);
      for (std::uint32_t info : {r[RB_COLOR_INFO], r[RB_COLOR1_INFO], r[RB_COLOR1_INFO + 1], r[RB_COLOR1_INFO + 2]}) {
        auto& h = planned_[std::make_tuple(0u, info & 0xFFFu, pitch, edram_format((info >> 16) & 0xFu))];
        h = std::max(h, bottom);
      }
      auto& hz = planned_[std::make_tuple(1u, r[RB_DEPTH_INFO] & 0xFFFu, pitch, 0u)];
      hz = std::max(hz, bottom);
    }
  }

  std::uint32_t planned(const std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>& key,
                        std::uint32_t fallback) const {
    auto it = planned_.find(key);
    return it != planned_.end() ? std::max(it->second, fallback) : fallback;
  }

  Image& color_target(std::uint32_t info, std::uint32_t pitch, std::uint32_t height) {
    const auto key = std::make_tuple(0u, info & 0xFFFu, pitch, edram_format((info >> 16) & 0xFu));
    auto it = targets_.find(key);
    if (it != targets_.end()) return it->second;
    height = planned(key, height);
    Image im = gpu_.image(VK_IMAGE_TYPE_2D, VK_IMAGE_VIEW_TYPE_2D, pitch, height, 1, color_format((info >> 16) & 0xFu),
                          VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                              VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                          VK_IMAGE_ASPECT_COLOR_BIT);
    const VkClearColorValue zero{{0, 0, 0, 0}};
    const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(gpu_.cmd, im.image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &r);
    gpu_.barrier();
    return targets_[key] = im;
  }

  Image& depth_target(std::uint32_t info, std::uint32_t pitch, std::uint32_t height) {
    const auto key = std::make_tuple(1u, info & 0xFFFu, pitch, 0u);
    auto it = targets_.find(key);
    if (it != targets_.end()) return it->second;
    height = planned(key, height);
    Image im = gpu_.image(VK_IMAGE_TYPE_2D, VK_IMAGE_VIEW_TYPE_2D, pitch, height, 1, VK_FORMAT_D32_SFLOAT,
                          VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                              VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                          VK_IMAGE_ASPECT_DEPTH_BIT);
    // Start from the clear value the frame began with: the previous frame's
    // resolve cleared EDRAM depth to it.
    const VkClearDepthStencilValue start{float(cap_.regs0[RB_DEPTH_CLEAR] >> 8) / 16777215.0f, 0};
    const VkImageSubresourceRange r{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    vkCmdClearDepthStencilImage(gpu_.cmd, im.image, VK_IMAGE_LAYOUT_GENERAL, &start, 1, &r);
    gpu_.barrier();
    return targets_[key] = im;
  }

  void end_rendering() {
    if (!rendering_) return;
    vkCmdEndRendering(gpu_.cmd);
    rendering_ = false;
    cur_color_ = cur_depth_ = nullptr;
  }

  void begin_rendering(Image* color, Image* depth) {
    if (rendering_ && color == cur_color_ && depth == cur_depth_) return;
    end_rendering();
    gpu_.barrier();
    VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    VkRenderingAttachmentInfo da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    std::uint32_t w = 1u << 14, h = 1u << 14;
    if (color) {
      ca.imageView = color->view;
      ca.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
      ca.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
      ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
      ri.colorAttachmentCount = 1;
      ri.pColorAttachments = &ca;
      w = std::min(w, color->width);
      h = std::min(h, color->height);
    }
    if (depth) {
      da.imageView = depth->view;
      da.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
      da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
      da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
      ri.pDepthAttachment = &da;
      w = std::min(w, depth->width);
      h = std::min(h, depth->height);
    }
    ri.renderArea = {{0, 0}, {w, h}};
    ri.layerCount = 1;
    vkCmdBeginRendering(gpu_.cmd, &ri);
    rendering_ = true;
    cur_color_ = color;
    cur_depth_ = depth;
  }

  // ---- Resolves -------------------------------------------------------------------
  void resolve(const std::vector<std::uint32_t>& r) {
    const std::uint32_t ctl = r[RB_COPY_CONTROL];
    const std::uint32_t src = ctl & 7u, command = (ctl >> 20) & 3u;
    const std::uint32_t pitch = r[RB_SURFACE_INFO] & 0x3FFFu;
    const std::uint32_t dest = r[RB_COPY_DEST_BASE] & 0x1FFFF000u;
    const std::uint32_t dw = r[RB_COPY_DEST_PITCH] & 0x3FFFu, dh = (r[RB_COPY_DEST_PITCH] >> 16) & 0x3FFFu;
    const std::uint32_t dfmt = (r[RB_COPY_DEST_INFO] >> 7) & 0x3Fu;
    const std::uint32_t tl = r[PA_SC_WINDOW_SCISSOR_TL], br = r[PA_SC_WINDOW_SCISSOR_BR];
    const std::uint32_t x0 = tl & 0x7FFFu, y0 = (tl >> 16) & 0x7FFFu;
    std::uint32_t x1 = br & 0x7FFFu, y1 = (br >> 16) & 0x7FFFu;
    end_rendering();
    gpu_.barrier();
    ++stats_.resolves;
    if (src == 4 && command != 3 && dw && dh && pitch) {
      // Depth resolve (shadow maps, depth for later passes): the texture reads it
      // as 24_8 or 24_8_FLOAT, whose first component is the depth. Keep it as R32F.
      Image& z = depth_target(r[RB_DEPTH_INFO], pitch, std::max(y1, dh));
      auto it = resolved_.find(dest);
      if (it == resolved_.end() || it->second.width != dw || it->second.height != dh ||
          it->second.format != VK_FORMAT_R32_SFLOAT) {
        resolved_[dest] = gpu_.image(VK_IMAGE_TYPE_2D, VK_IMAGE_VIEW_TYPE_2D, dw, dh, 1, VK_FORMAT_R32_SFLOAT,
                                     VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                         VK_IMAGE_USAGE_SAMPLED_BIT,
                                     VK_IMAGE_ASPECT_COLOR_BIT);
        sub_textures_.erase(dest);
      }
      Image& dst = resolved_[dest];
      const std::uint32_t w = std::min({x1, z.width, dw}), h = std::min({y1, z.height, dh});
      if (w && h) {
        Buffer b = gpu_.buffer(VkDeviceSize(z.width) * z.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                                                        VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        VkBufferImageCopy c{};
        c.bufferRowLength = z.width;
        c.imageSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
        c.imageExtent = {w, h, 1};
        vkCmdCopyImageToBuffer(gpu_.cmd, z.image, VK_IMAGE_LAYOUT_GENERAL, b.buffer, 1, &c);
        gpu_.barrier();
        c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        vkCmdCopyBufferToImage(gpu_.cmd, b.buffer, dst.image, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
        gpu_.barrier();
        staging_.push_back(b);
      }
      ++resolve_generation_[dest];
    }
    if (src < 4 && command != 3 && dw && dh && pitch) {
      const std::uint32_t info = src == 0 ? r[RB_COLOR_INFO] : r[RB_COLOR1_INFO + src - 1];
      Image& rt = color_target(info, pitch, std::max(y1, dh));
      const VkFormat f = dfmt == 6 ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_R16G16B16A16_SFLOAT;
      Image* dst = nullptr;
      std::uint32_t key = dest;
      // Tiled rendering resolves each screen band to the band's rows of one texture:
      // the destination base moves down by the band's offset. Find that texture.
      const std::uint32_t bpp = dfmt == 6 ? 4u : (dfmt == 30 ? 2u : 8u);
      const std::uint32_t row = ((dw + 31u) & ~31u) * bpp;
      const std::int32_t woff_y = sign15((r[PA_SC_WINDOW_OFFSET] >> 16) & 0x7FFFu);
      int dy = woff_y;  // rows from the screen-space source to the destination image
      for (auto& kv : resolved_) {
        const Image& im = kv.second;
        if (kv.first >= dest || im.width != dw || im.format != f) continue;
        const std::uint32_t off = dest - kv.first;
        if (off % row || off / row >= im.height) continue;
        key = kv.first;
        dy = int(off / row) + woff_y;
        break;
      }
      auto it = resolved_.find(key);
      if (it != resolved_.end() && it->second.width == dw && it->second.height >= dh && it->second.format == f) {
        dst = &it->second;
      } else {
        resolved_[dest] = gpu_.image(VK_IMAGE_TYPE_2D, VK_IMAGE_VIEW_TYPE_2D, dw, dh, 1, f,
                                     VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                         VK_IMAGE_USAGE_SAMPLED_BIT,
                                     VK_IMAGE_ASPECT_COLOR_BIT);
        dst = &resolved_[dest];
        const VkClearColorValue zero{{0, 0, 0, 1}};
        const VkImageSubresourceRange rr{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(gpu_.cmd, dst->image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &rr);
        gpu_.barrier();
        sub_textures_.erase(dest);
      }
      x1 = std::min({x1, rt.width, dw});
      y1 = std::min({y1, rt.height, dh});
      if (x1 > x0 && y1 > y0) {
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[0] = {int(x0), int(y0), 0};
        blit.srcOffsets[1] = {int(x1), int(y1), 1};
        blit.dstOffsets[0] = {int(x0), int(y0) + dy, 0};
        blit.dstOffsets[1] = {int(x1), int(y1) + dy, 1};
        if (blit.dstOffsets[0].y >= 0 && std::uint32_t(blit.dstOffsets[1].y) <= dst->height)
          vkCmdBlitImage(gpu_.cmd, rt.image, VK_IMAGE_LAYOUT_GENERAL, dst->image, VK_IMAGE_LAYOUT_GENERAL, 1, &blit,
                         VK_FILTER_NEAREST);
        gpu_.barrier();
      }
      ++resolve_generation_[key];
      last_resolve_ = key;
      if ((ctl >> 8) & 1u) {  // colour clear (value from RB_COLOR_CLEAR, read as A8R8G8B8)
        const std::uint32_t c = r[RB_COLOR_CLEAR];
        const VkClearColorValue cv{{((c >> 16) & 0xFF) / 255.0f, ((c >> 8) & 0xFF) / 255.0f, (c & 0xFF) / 255.0f,
                                    (c >> 24) / 255.0f}};
        const VkImageSubresourceRange rr{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(gpu_.cmd, rt.image, VK_IMAGE_LAYOUT_GENERAL, &cv, 1, &rr);
        gpu_.barrier();
      }
    }
    if ((ctl >> 9) & 1u && pitch) {  // depth clear, D24S8 value in RB_DEPTH_CLEAR
      Image& z = depth_target(r[RB_DEPTH_INFO], pitch, std::max(y1, 16u));
      const VkClearDepthStencilValue zv{float(r[RB_DEPTH_CLEAR] >> 8) / 16777215.0f, 0};
      const VkImageSubresourceRange rr{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
      vkCmdClearDepthStencilImage(gpu_.cmd, z.image, VK_IMAGE_LAYOUT_GENERAL, &zv, 1, &rr);
      gpu_.barrier();
    }
  }

  // ---- Textures -----------------------------------------------------------------------
  VkImageView texture2d(const std::uint32_t* d) {
    const std::uint32_t base = d[1] & 0x1FFFF000u;
    const std::uint32_t w = (d[2] & 0x1FFFu) + 1, h = ((d[2] >> 13) & 0x1FFFu) + 1;
    auto rit = resolved_.find(base);
    if (rit != resolved_.end()) {  // a texture the frame resolved earlier
      Image& src = rit->second;
      if (src.width == w && src.height == h) return src.view;
      const auto key = std::make_tuple(w, h, resolve_generation_[base]);
      auto& subs = sub_textures_[base];
      auto sit = subs.find(key);
      if (sit != subs.end()) return sit->second.view;
      end_rendering();
      gpu_.barrier();
      Image im = gpu_.image(VK_IMAGE_TYPE_2D, VK_IMAGE_VIEW_TYPE_2D, w, h, 1, src.format,
                            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
      VkImageCopy c{};
      c.srcSubresource = c.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
      c.extent = {std::min(w, src.width), std::min(h, src.height), 1};
      vkCmdCopyImage(gpu_.cmd, src.image, VK_IMAGE_LAYOUT_GENERAL, im.image, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
      gpu_.barrier();
      return (subs[key] = im).view;
    }
    std::uint32_t dd[6];
    std::memcpy(dd, d, sizeof dd);
    const xenos::TextureInfo t = xenos::parse_fetch(dd);
    const auto key = std::make_tuple(base, t.format, w, h);
    auto it = textures_.find(key);
    if (it != textures_.end()) return it->second.view;
    if (!t.valid) {
      if (std::getenv("WOS_REPLAY_STATS"))
        std::fprintf(stderr, "[texture] fallback for fetch %08X %08X %08X %08X %08X %08X\n", dd[0], dd[1], dd[2],
                     dd[3], dd[4], dd[5]);
      ++stats_.texture_fallbacks;
      textures_[key] = dummy2d_;
      return dummy2d_.view;
    }
    const auto& mem = cap_.memory;
    const auto px = xenos::decode(t, [&](std::uint32_t a, std::uint8_t* dst, std::uint32_t n) {
      for (std::uint32_t i = 0; i < n; ++i) {
        const std::uint32_t p = (a + i) & 0x1FFFFFFFu;
        dst[i] = mem[p];
      }
    });
    end_rendering();
    gpu_.barrier();
    Image im = gpu_.image(VK_IMAGE_TYPE_2D, VK_IMAGE_VIEW_TYPE_2D, t.width, t.height, 1, VK_FORMAT_R8G8B8A8_UNORM,
                          VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    Buffer staging = gpu_.buffer(VkDeviceSize(px.size()) * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    std::memcpy(staging.map, px.data(), px.size() * 4);
    VkBufferImageCopy c{};
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    c.imageExtent = {t.width, t.height, 1};
    vkCmdCopyBufferToImage(gpu_.cmd, staging.buffer, im.image, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
    gpu_.barrier();
    staging_.push_back(staging);
    ++stats_.textures;
    return (textures_[key] = im).view;
  }

  VkSampler sampler(const std::uint32_t* d) {
    const std::uint32_t cx = (d[0] >> 10) & 7u, cy = (d[0] >> 13) & 7u;
    const std::uint32_t mag = (d[3] >> 19) & 3u, min = (d[3] >> 21) & 3u;
    const std::uint32_t key = cx | cy << 3 | mag << 6 | min << 8;
    auto it = samplers_.find(key);
    if (it != samplers_.end()) return it->second;
    VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sci.magFilter = mag == 0 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    sci.minFilter = min == 0 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sci.addressModeU = address_mode(cx);
    sci.addressModeV = address_mode(cy);
    sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.maxLod = 0;
    sci.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    VkSampler s;
    VK(vkCreateSampler(gpu_.device, &sci, nullptr, &s));
    return samplers_[key] = s;
  }

  // ---- Pipelines --------------------------------------------------------------------
  VkShaderModule module(bool pixel, std::uint32_t id) {
    auto& cache = pixel ? ps_ : vs_;
    auto it = cache.find(id);
    if (it != cache.end()) return it->second;
    char name[64];
    std::snprintf(name, sizeof name, "/%s_%03u.spv", pixel ? "ps" : "vs", id);
    const auto spv = read_file(shader_dir_ + name);
    return cache[id] = spv.empty() ? VK_NULL_HANDLE : gpu_.shader(spv);
  }

  struct PipelineKey {
    std::uint32_t vs, ps, topology, restart, rect, color_format, depth_format, blend, mask, depth;
    bool operator<(const PipelineKey& o) const {
      return std::tie(vs, ps, topology, restart, rect, color_format, depth_format, blend, mask, depth) <
             std::tie(o.vs, o.ps, o.topology, o.restart, o.rect, o.color_format, o.depth_format, o.blend, o.mask,
                      o.depth);
    }
  };

  VkPipeline pipeline(const PipelineKey& k) {
    auto it = pipelines_.find(k);
    if (it != pipelines_.end()) return it->second;
    VkPipelineShaderStageCreateInfo stages[3]{};
    std::uint32_t n = 0;
    stages[n++] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT,
                   module(false, k.vs), "main", nullptr};
    if (k.rect)
      stages[n++] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_GEOMETRY_BIT,
                     rect_gs_, "main", nullptr};
    stages[n++] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT,
                   debug_ps_ ? debug_ps_ : module(true, k.ps), "main", nullptr};
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VkPrimitiveTopology(k.topology);
    ia.primitiveRestartEnable = k.restart ? VK_TRUE : VK_FALSE;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = (debug_ps_ && !std::getenv("WOS_REPLAY_DEBUG_DEPTH")) ? VK_FALSE : ((k.depth >> 1) & 1u);
    ds.depthWriteEnable = (k.depth >> 2) & 1u;
    ds.depthCompareOp = VkCompareOp((k.depth >> 4) & 7u);  // Xenos and Vulkan share the order
    VkPipelineColorBlendAttachmentState ba{};
    const std::uint32_t cs = k.blend & 0x1Fu, co = (k.blend >> 5) & 7u, cd = (k.blend >> 8) & 0x1Fu;
    const std::uint32_t as = (k.blend >> 16) & 0x1Fu, ao = (k.blend >> 21) & 7u, ad = (k.blend >> 24) & 0x1Fu;
    ba.blendEnable = !(cs == 1 && cd == 0 && co == 0 && as == 1 && ad == 0 && ao == 0);
    ba.srcColorBlendFactor = blend_factor(cs);
    ba.dstColorBlendFactor = blend_factor(cd);
    ba.colorBlendOp = blend_op(co);
    ba.srcAlphaBlendFactor = blend_factor(as);
    ba.dstAlphaBlendFactor = blend_factor(ad);
    ba.alphaBlendOp = blend_op(ao);
    ba.colorWriteMask = k.mask & 0xFu;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = k.color_format ? 1 : 0;
    cb.pAttachments = &ba;
    const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
                                  VK_DYNAMIC_STATE_BLEND_CONSTANTS};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 3;
    dy.pDynamicStates = dyn;
    const VkFormat cf = VkFormat(k.color_format);
    VkPipelineRenderingCreateInfo pr{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    pr.colorAttachmentCount = k.color_format ? 1 : 0;
    pr.pColorAttachmentFormats = &cf;
    pr.depthAttachmentFormat = VkFormat(k.depth_format);
    VkGraphicsPipelineCreateInfo gci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gci.pNext = &pr;
    gci.stageCount = n;
    gci.pStages = stages;
    gci.pVertexInputState = &vi;
    gci.pInputAssemblyState = &ia;
    gci.pViewportState = &vp;
    gci.pRasterizationState = &rs;
    gci.pMultisampleState = &ms;
    gci.pDepthStencilState = &ds;
    gci.pColorBlendState = &cb;
    gci.pDynamicState = &dy;
    gci.layout = layout_;
    VkPipeline p;
    VK(vkCreateGraphicsPipelines(gpu_.device, VK_NULL_HANDLE, 1, &gci, nullptr, &p));
    return pipelines_[k] = p;
  }

  // ---- Draws ----------------------------------------------------------------------------
  VkDeviceSize push_uniform(const void* data, std::size_t size) {
    const VkDeviceSize align = std::max<VkDeviceSize>(gpu_.limits.minUniformBufferOffsetAlignment, 16);
    uniform_at_ = (uniform_at_ + align - 1) & ~(align - 1);
    if (uniform_at_ + size > uniforms_.size) {
      std::fprintf(stderr, "uniform buffer full\n");
      std::exit(1);
    }
    std::memcpy(static_cast<std::uint8_t*>(uniforms_.map) + uniform_at_, data, size);
    const VkDeviceSize at = uniform_at_;
    uniform_at_ += size;
    return at;
  }

  std::uint32_t mem32(std::uint32_t addr) const {
    std::uint32_t v;
    std::memcpy(&v, &cap_.memory[addr & 0x1FFFFFFCu], 4);
    return v;
  }

  bool build_indices(const Draw& d, const std::vector<std::uint32_t>& r, std::uint32_t prim,
                     std::vector<std::uint32_t>& out, bool& restart) {
    const std::uint32_t count = d.initiator >> 16, source = (d.initiator >> 6) & 3u;
    const bool is32 = (d.initiator >> 11) & 1u;
    const std::uint32_t endian = d.index_size >> 30;
    std::vector<std::uint32_t> idx;
    idx.reserve(count);
    if (source == 0) {
      const std::uint32_t base = d.index_base & 0x1FFFFFFFu;
      for (std::uint32_t i = 0; i < count; ++i) {
        if (is32) {
          idx.push_back(gpu_swap(mem32(base + 4 * i), endian));
        } else {
          const std::uint32_t a = base + 2 * i;
          const std::uint32_t w = gpu_swap(mem32(a), endian);
          idx.push_back((a & 2u) ? (w >> 16) : (w & 0xFFFFu));
        }
      }
    } else if (source == 2) {
      for (std::uint32_t i = 0; i < count; ++i) idx.push_back(i);
    } else {
      return false;  // indices inline in the packet: not captured yet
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
    } else {
      out = std::move(idx);
    }
    return true;
  }

  void draw(const Draw& d, const std::vector<std::uint32_t>& r) {
    const std::uint32_t mode = r[RB_MODECONTROL] & 7u;
    if (mode == 6) {
      resolve(r);
      return;
    }
    const std::uint32_t prim = d.initiator & 0x3Fu;
    if (prim == 1) {
      ++stats_.skipped_points;
      return;
    }
    std::uint32_t topology;
    bool rect = false;
    switch (prim) {
      case 2: topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; break;
      case 3: topology = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP; break;
      case 4: case 13: topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; break;
      case 5: topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN; break;
      case 6: topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; break;
      case 8: topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; rect = true; break;
      default: ++stats_.skipped_other; return;
    }
    if ((mode != 4 && mode != 5) || (rect && rect_gs_ == VK_NULL_HANDLE)) {
      ++stats_.skipped_other;
      return;
    }
    if (!module(false, d.vs) || !module(true, d.ps)) {
      ++stats_.missing_shader;
      return;
    }
    const std::uint32_t pitch = r[RB_SURFACE_INFO] & 0x3FFFu;
    if (!pitch) {
      ++stats_.skipped_other;
      return;
    }
    const std::uint32_t tl = r[PA_SC_WINDOW_SCISSOR_TL], br = r[PA_SC_WINDOW_SCISSOR_BR];
    const std::uint32_t sbr = r[PA_SC_SCREEN_SCISSOR_BR];
    std::uint32_t x0 = tl & 0x7FFFu, y0 = (tl >> 16) & 0x7FFFu;
    std::uint32_t x1 = std::min(br & 0x7FFFu, sbr & 0x7FFFu), y1 = std::min((br >> 16) & 0x7FFFu, (sbr >> 16) & 0x7FFFu);
    const std::uint32_t height = std::clamp(y1, 16u, 2048u);
    const std::uint32_t mask = r[RB_COLOR_MASK] & 0xFu;
    const std::uint32_t depthctl = r[RB_DEPTHCONTROL];
    Image* color = (mode == 4) ? &color_target(r[RB_COLOR_INFO], pitch, height) : nullptr;
    Image* depth = ((depthctl & 6u) || mode == 5) ? &depth_target(r[RB_DEPTH_INFO], pitch, height) : nullptr;
    if (!color && !depth) {
      ++stats_.skipped_other;
      return;
    }

    std::vector<std::uint32_t> idx;
    bool restart = false;
    if (!build_indices(d, r, prim, idx, restart) || idx.empty()) {
      ++stats_.skipped_other;
      return;
    }
    if (topology != VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP && topology != VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN &&
        topology != VK_PRIMITIVE_TOPOLOGY_LINE_STRIP)
      restart = false;

    // Textures (may record copies, so before rendering starts).
    VkDescriptorImageInfo tex1d[32], tex2d[32], tex3d[32], texcube[32], samp[32];
    for (std::uint32_t s = 0; s < 32; ++s) {
      const std::uint32_t* f = &r[FETCH_CONSTANTS + s * 6];
      tex1d[s] = {VK_NULL_HANDLE, dummy1d_.view, VK_IMAGE_LAYOUT_GENERAL};
      tex2d[s] = {VK_NULL_HANDLE, dummy2d_.view, VK_IMAGE_LAYOUT_GENERAL};
      tex3d[s] = {VK_NULL_HANDLE, dummy3d_.view, VK_IMAGE_LAYOUT_GENERAL};
      texcube[s] = {VK_NULL_HANDLE, dummycube_.view, VK_IMAGE_LAYOUT_GENERAL};
      samp[s] = {sampler(f), VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
      if ((f[0] & 3u) == 2u && ((f[5] >> 9) & 3u) == 1u) tex2d[s].imageView = texture2d(f);
    }

    // Constants and state.
    const VkDeviceSize vs_at = push_uniform(&r[ALU_CONSTANTS], 4096);
    const VkDeviceSize ps_at = push_uniform(&r[ALU_CONSTANTS + 0x400], 4096);
    WosState st{};
    std::memcpy(st.fetch, &r[FETCH_CONSTANTS], sizeof st.fetch);
    for (int i = 0; i < 32; ++i) {
      const std::uint32_t v = r[LOOP_CONSTANTS + std::uint32_t(i)];
      st.loops[i][0] = int(v & 0xFFu);
      st.loops[i][1] = int((v >> 8) & 0xFFu);
      st.loops[i][2] = int(std::int8_t((v >> 16) & 0xFFu));
    }
    std::memcpy(st.bools, &r[BOOL_CONSTANTS], sizeof st.bools);
    const std::uint32_t cc = r[RB_COLORCONTROL];
    if ((cc >> 3) & 1u && !std::getenv("WOS_REPLAY_NO_ALPHA_TEST")) {
      const std::uint32_t func = cc & 7u;
      if (func == 4 || func == 6) {  // greater / greater-equal: clip(alpha - ref)
        st.spec |= 2u;               // SPEC_CONSTANT_ALPHA_TEST
        st.alpha_threshold = as_float(r[RB_ALPHA_REF]);
      }
    }
    st.vertex_index_offset = float(std::int32_t(r[VGT_INDX_OFFSET]));
    const std::uint32_t vte = r[PA_CL_VTE_CNTL];
    const float xs = (vte & 1u) ? as_float(r[PA_CL_VPORT_XSCALE]) : 1.0f;
    const float xo = (vte & 2u) ? as_float(r[PA_CL_VPORT_XSCALE + 1]) : 0.0f;
    const float ys = (vte & 4u) ? as_float(r[PA_CL_VPORT_XSCALE + 2]) : 1.0f;
    const float yo = (vte & 8u) ? as_float(r[PA_CL_VPORT_XSCALE + 3]) : 0.0f;
    const float zs = (vte & 16u) ? as_float(r[PA_CL_VPORT_XSCALE + 4]) : 1.0f;
    const float zo = (vte & 32u) ? as_float(r[PA_CL_VPORT_XSCALE + 5]) : 0.0f;
    Image* target = color ? color : depth;
    const float W = float(target->width), H = float(target->height);
    st.pos_scale[0] = 2.0f * xs / W;
    st.pos_scale[1] = 2.0f * ys / H;
    st.pos_scale[2] = zs;
    st.pos_offset[0] = 2.0f * xo / W - 1.0f;
    st.pos_offset[1] = 2.0f * yo / H - 1.0f;
    st.pos_offset[2] = zo;
    const VkDeviceSize st_at = push_uniform(&st, sizeof st);

    VkDescriptorSet set;
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = descriptor_pool_;
    dai.descriptorSetCount = 1;
    dai.pSetLayouts = &set_layout_;
    VK(vkAllocateDescriptorSets(gpu_.device, &dai, &set));
    const VkDescriptorBufferInfo vsb{uniforms_.buffer, vs_at, 4096}, psb{uniforms_.buffer, ps_at, 4096},
        stb{uniforms_.buffer, st_at, sizeof st}, shb{shared_.buffer, 0, VK_WHOLE_SIZE};
    VkWriteDescriptorSet w[9]{};
    auto write = [&](int i, std::uint32_t binding, VkDescriptorType type, std::uint32_t count,
                     const VkDescriptorBufferInfo* b, const VkDescriptorImageInfo* im) {
      w[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, binding, 0, count, type, im, b, nullptr};
    };
    write(0, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, &vsb, nullptr);
    write(1, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, &stb, nullptr);
    write(2, 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, &shb, nullptr);
    write(3, 3, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 32, nullptr, tex1d);
    write(4, 4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 32, nullptr, tex2d);
    write(5, 5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 32, nullptr, tex3d);
    write(6, 6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 32, nullptr, texcube);
    write(7, 7, VK_DESCRIPTOR_TYPE_SAMPLER, 32, nullptr, samp);
    write(8, 8, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, &psb, nullptr);
    vkUpdateDescriptorSets(gpu_.device, 9, w, 0, nullptr);

    // Indices.
    const VkDeviceSize ib_at = (index_at_ + 3) & ~VkDeviceSize(3);
    if (ib_at + idx.size() * 4 > indices_.size) {
      std::fprintf(stderr, "index buffer full\n");
      std::exit(1);
    }
    std::memcpy(static_cast<std::uint8_t*>(indices_.map) + ib_at, idx.data(), idx.size() * 4);
    index_at_ = ib_at + idx.size() * 4;

    PipelineKey k{d.vs, d.ps, topology, restart ? 1u : 0u, rect ? 1u : 0u,
                  color ? std::uint32_t(color->format) : 0u, depth ? std::uint32_t(VK_FORMAT_D32_SFLOAT) : 0u,
                  r[RB_BLENDCONTROL0], mask, depthctl & 0x76u};
    const VkPipeline p = pipeline(k);
    begin_rendering(color, depth);
    vkCmdBindPipeline(gpu_.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
    vkCmdBindDescriptorSets(gpu_.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set, 0, nullptr);
    vkCmdBindIndexBuffer(gpu_.cmd, indices_.buffer, ib_at, VK_INDEX_TYPE_UINT32);
    const VkViewport v{0, 0, W, H, 0.0f, 1.0f};
    vkCmdSetViewport(gpu_.cmd, 0, 1, &v);
    x1 = std::min(x1, target->width);
    y1 = std::min(y1, target->height);
    if (x0 >= x1 || y0 >= y1) {
      x0 = y0 = 0;
      x1 = target->width;
      y1 = target->height;
    }
    const VkRect2D sc{{int(x0), int(y0)}, {x1 - x0, y1 - y0}};
    vkCmdSetScissor(gpu_.cmd, 0, 1, &sc);
    float bc[4];
    for (int i = 0; i < 4; ++i) bc[i] = as_float(r[RB_BLEND_RED + std::uint32_t(i)]);
    vkCmdSetBlendConstants(gpu_.cmd, bc);
    vkCmdDrawIndexed(gpu_.cmd, std::uint32_t(idx.size()), 1, 0, 0, 0);
    ++stats_.drawn;
  }

  // ---- Readback -----------------------------------------------------------------------
  Buffer readback(Image& im) {
    VkDeviceSize bpp = 8;
    if (im.format == VK_FORMAT_R8G8B8A8_UNORM || im.format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 ||
        im.format == VK_FORMAT_R16G16_SFLOAT || im.format == VK_FORMAT_R32_SFLOAT)
      bpp = 4;
    Buffer b = gpu_.buffer(VkDeviceSize(im.width) * im.height * bpp, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    VkBufferImageCopy c{};
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    c.imageExtent = {im.width, im.height, 1};
    vkCmdCopyImageToBuffer(gpu_.cmd, im.image, VK_IMAGE_LAYOUT_GENERAL, b.buffer, 1, &c);
    return b;
  }

  static float half(std::uint16_t h) {
    const std::uint32_t s = (h >> 15) & 1u, e = (h >> 10) & 31u, m = h & 1023u;
    float v;
    if (e == 0) v = std::ldexp(float(m), -24);
    else if (e == 31) v = m ? std::nanf("") : 65504.0f;
    else v = std::ldexp(float(m | 1024u), int(e) - 25);
    return s ? -v : v;
  }

  std::vector<std::uint32_t> to_rgba8(const Image& im, const Buffer& b) {
    std::vector<std::uint32_t> px(std::size_t(im.width) * im.height);
    if (im.format == VK_FORMAT_R8G8B8A8_UNORM) {
      std::memcpy(px.data(), b.map, px.size() * 4);
      for (auto& p : px) p |= 0xFF000000u;  // show colour, not the alpha the game keeps
      return px;
    }
    if (im.format != VK_FORMAT_R16G16B16A16_SFLOAT) {  // other formats: first channel as grey
      const auto* f = static_cast<const std::uint8_t*>(b.map);
      for (std::size_t i = 0; i < px.size(); ++i) {
        float v = 0;
        if (im.format == VK_FORMAT_R32_SFLOAT || im.format == VK_FORMAT_R32G32_SFLOAT) {
          std::memcpy(&v, f + i * (im.format == VK_FORMAT_R32_SFLOAT ? 4 : 8), 4);
        } else if (im.format == VK_FORMAT_R16G16_SFLOAT) {
          std::uint16_t hv;
          std::memcpy(&hv, f + i * 4, 2);
          v = half(hv);
        } else {
          std::uint32_t w;
          std::memcpy(&w, f + i * 4, 4);
          v = float(w & 1023u) / 1023.0f;
        }
        const std::uint32_t g = std::uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
        px[i] = g | (g << 8) | (g << 16) | 0xFF000000u;
      }
      return px;
    }
    const auto* h = static_cast<const std::uint16_t*>(b.map);
    if (std::getenv("WOS_REPLAY_STATS")) {
      float lo[4] = {1e30f, 1e30f, 1e30f, 1e30f}, hi[4] = {-1e30f, -1e30f, -1e30f, -1e30f};
      std::size_t nan = 0;
      for (std::size_t i = 0; i < px.size(); ++i)
        for (int k = 0; k < 4; ++k) {
          const float v = half(h[i * 4 + std::size_t(k)]);
          if (std::isnan(v)) { ++nan; continue; }
          lo[k] = std::min(lo[k], v);
          hi[k] = std::max(hi[k], v);
        }
      std::fprintf(stderr, "[stats] %ux%u r %g..%g g %g..%g b %g..%g a %g..%g nan %zu\n", im.width, im.height, lo[0],
                   hi[0], lo[1], hi[1], lo[2], hi[2], lo[3], hi[3], nan);
    }
    const char* ex = std::getenv("WOS_REPLAY_EXPOSURE");  // brighten float targets to look at them
    const float exposure = ex ? float(std::atof(ex)) : 1.0f;
    for (std::size_t i = 0; i < px.size(); ++i) {
      std::uint32_t c[3];
      for (int k = 0; k < 3; ++k) {
        const float v = std::clamp(half(h[i * 4 + std::size_t(k)]) * exposure, 0.0f, 1.0f);
        c[k] = std::uint32_t(std::lround(v * 255.0f));
      }
      px[i] = c[0] | (c[1] << 8) | (c[2] << 16) | 0xFF000000u;
    }
    return px;
  }

  Capture& cap_;
  std::string shader_dir_;
  Gpu gpu_;
  Stats stats_;
  Buffer shared_, uniforms_, indices_;
  std::vector<Buffer> staging_;
  VkDeviceSize uniform_at_ = 0, index_at_ = 0;
  Image dummy1d_, dummy2d_, dummy3d_, dummycube_;
  VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
  VkPipelineLayout layout_ = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
  VkShaderModule rect_gs_ = VK_NULL_HANDLE;
  VkShaderModule debug_ps_ = VK_NULL_HANDLE;
  std::map<std::uint32_t, VkShaderModule> vs_, ps_;
  std::map<PipelineKey, VkPipeline> pipelines_;
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>, Image> targets_;
  std::map<std::uint32_t, Image> resolved_;
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>, std::uint32_t> planned_;
  std::map<std::uint32_t, unsigned> resolve_generation_;
  std::map<std::uint32_t, std::map<std::tuple<std::uint32_t, std::uint32_t, unsigned>, Image>> sub_textures_;
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>, Image> textures_;
  std::map<std::uint32_t, VkSampler> samplers_;
  std::uint32_t last_resolve_ = 0;
  bool rendering_ = false;
  Image* cur_color_ = nullptr;
  Image* cur_depth_ = nullptr;
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::fprintf(stderr, "usage: %s capture.wcap shader_dir out.png [--dump dir] [--stop draws]\n", argv[0]);
    return 2;
  }
  const char* dump = nullptr;
  std::size_t stop = ~std::size_t(0);
  for (int i = 4; i + 1 < argc; i += 2) {
    if (std::strcmp(argv[i], "--dump") == 0) dump = argv[i + 1];
    if (std::strcmp(argv[i], "--stop") == 0) stop = std::size_t(std::strtoull(argv[i + 1], nullptr, 10));
  }
  auto cap = std::make_unique<Capture>();
  if (!load_capture(argv[1], *cap)) {
    std::fprintf(stderr, "cannot read capture %s\n", argv[1]);
    return 1;
  }
  Replay replay(*cap, argv[2]);
  return replay.run(argv[3], dump, stop);
}
