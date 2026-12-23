// SPDX-License-Identifier: MIT
// Shared definitions for shaders that XenosRecomp translates in WOS mode
// (tools/render/xenosrecomp-wos.patch). Parts follow XenosRecomp's
// shader_common.h (MIT, Copyright (c) 2025 hedge-dev and contributors).
//
// Binding model (one root signature for every draw):
//   b0  WosAluConstants   float4 C[256]: the stage's half of the 512 ALU constants
//   b1  WosState          fetch constants, loop and bool constants, draw state
//   t0  g_Shared          the 512 MB of guest physical memory (vertex pulling)
//   t1..                  textures by fetch slot, one table per dimension
//   s0..s31               samplers by fetch slot
// Vulkan (SPIR-V from the same HLSL), all in set 0: binding 0 vertex constants,
// 8 pixel constants, 1 state, 2 shared memory, 3/4/5/6 1D/2D/3D/cube textures,
// 7 samplers. tools/render/wcap_replay.cpp uses this layout.
#ifndef WOS_XENOS_COMMON_HLSLI
#define WOS_XENOS_COMMON_HLSLI

#define SPEC_CONSTANT_R11G11B10_NORMAL (1 << 0)
#define SPEC_CONSTANT_ALPHA_TEST       (1 << 1)

#define FLT_MIN asfloat(0xff7fffff)
#define FLT_MAX asfloat(0x7f7fffff)

#ifdef WOS_PIXEL_SHADER
[[vk::binding(8, 0)]]
#else
[[vk::binding(0, 0)]]
#endif
cbuffer WosAluConstants : register(b0)
{
    float4 g_C[256];
};
#define C(INDEX) g_C[clamp(int(INDEX), 0, 255)]

[[vk::binding(1, 0)]] cbuffer WosState : register(b1)
{
    uint4 g_Fetch[48];          // 32 fetch slots x 6 dwords (96 vertex fetch constants x 2)
    int4 i0, i1, i2, i3, i4, i5, i6, i7, i8, i9, i10, i11, i12, i13, i14, i15,
         i16, i17, i18, i19, i20, i21, i22, i23, i24, i25, i26, i27, i28, i29, i30, i31;
    uint4 g_BoolConstants[2];   // 256 bool constants
    float2 g_HalfPixelOffset;
    float g_AlphaThreshold;
    uint g_SpecConstantBits;
    float g_VertexIndexOffset;  // VGT_INDX_OFFSET
    float g_PixelShrink;        // 1 - 1 / scale of a target drawn larger than the game's (0: the same)
    uint g_Pad1, g_Pad2;
    float4 g_PosScale;          // Xenos viewport (PA_CL_VPORT_*, PA_CL_VTE_CNTL) folded
    float4 g_PosOffset;         // into clip space by the host: pos.xyz = pos.xyz * scale + offset * w
};

float4 wos_position(float4 p)
{
    p.xyz = p.xyz * g_PosScale.xyz + g_PosOffset.xyz * p.w;
    return p;
}

// SV_Position as the console's pixel position, in pixels of the game's size.
float2 wos_pixel(float2 p) { return p * (1.0 - g_PixelShrink) - 0.5; }

// WOS_SOLID: the variant for draws without alpha test. With no discard left in it
// the GPU can drop hidden pixels before it shades them.
#ifdef WOS_SOLID
uint g_SpecConstants() { return g_SpecConstantBits & ~SPEC_CONSTANT_ALPHA_TEST; }
#else
uint g_SpecConstants() { return g_SpecConstantBits; }
#endif

// Bool constant n (0..255; vertex shaders use 0..127, pixel shaders 128..255).
uint wos_bool(uint n)
{
    uint4 v = g_BoolConstants[(n >> 7) & 1];
    uint k = (n >> 5) & 3;
    uint w = k == 0 ? v.x : (k == 1 ? v.y : (k == 2 ? v.z : v.w));
    return (w >> (n & 31)) & 1;
}
#define g_Booleans (g_BoolConstants[0].x)
#define g_SwappedTexcoords 0u

[[vk::binding(2, 0)]] ByteAddressBuffer g_Shared : register(t0);

[[vk::binding(3, 0)]] Texture1D<float4> g_Texture1D[32] : register(t1, space1);
[[vk::binding(4, 0)]] Texture2D<float4> g_Texture2D[32] : register(t1, space2);
[[vk::binding(5, 0)]] Texture3D<float4> g_Texture3D[32] : register(t1, space3);
[[vk::binding(6, 0)]] TextureCube<float4> g_TextureCube[32] : register(t1, space4);
[[vk::binding(7, 0)]] SamplerState g_Sampler[32] : register(s0);

// Textures and samplers bind by fetch slot N, named sN by the translator.
#define WOS_SLOT(N) \
    static const uint s##N##_Texture1DDescriptorIndex = N; \
    static const uint s##N##_Texture2DDescriptorIndex = N; \
    static const uint s##N##_Texture3DDescriptorIndex = N; \
    static const uint s##N##_TextureCubeDescriptorIndex = N; \
    static const uint s##N##_SamplerDescriptorIndex = N;
WOS_SLOT(0) WOS_SLOT(1) WOS_SLOT(2) WOS_SLOT(3) WOS_SLOT(4) WOS_SLOT(5) WOS_SLOT(6) WOS_SLOT(7)
WOS_SLOT(8) WOS_SLOT(9) WOS_SLOT(10) WOS_SLOT(11) WOS_SLOT(12) WOS_SLOT(13) WOS_SLOT(14) WOS_SLOT(15)
WOS_SLOT(16) WOS_SLOT(17) WOS_SLOT(18) WOS_SLOT(19) WOS_SLOT(20) WOS_SLOT(21) WOS_SLOT(22) WOS_SLOT(23)
WOS_SLOT(24) WOS_SLOT(25) WOS_SLOT(26) WOS_SLOT(27) WOS_SLOT(28) WOS_SLOT(29) WOS_SLOT(30) WOS_SLOT(31)
#undef WOS_SLOT

// ---- Vertex pulling ---------------------------------------------------------
float wos_vertex_index(uint id) { return float(id) + g_VertexIndexOffset; }

uint wos_fetch_dword(uint index)  // dword `index` of the fetch constant registers
{
    uint4 v = g_Fetch[index >> 2];
    uint k = index & 3;
    return k == 0 ? v.x : (k == 1 ? v.y : (k == 2 ? v.z : v.w));
}

uint wos_swap(uint v, uint endian)
{
    if (endian == 1) return ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);  // 8in16
    if (endian == 2) return (v << 24) | ((v & 0xFF00u) << 8) | ((v >> 8) & 0xFF00u) | (v >> 24);  // 8in32
    if (endian == 3) return (v << 16) | (v >> 16);  // 16in32
    return v;
}

float wos_unorm(uint v, uint bits) { return float(v) / float((1u << bits) - 1u); }
float wos_snorm(uint v, uint bits)
{
    int s = int(v << (32 - bits)) >> (32 - bits);
    return max(float(s) / float((1u << (bits - 1)) - 1u), -1.0);
}
float wos_sint(uint v, uint bits) { return float(int(v << (32 - bits)) >> (32 - bits)); }

float wos_component(uint v, uint bits, uint isSigned, uint isInteger)
{
    if (isInteger != 0) return isSigned != 0 ? wos_sint(v, bits) : float(v);
    return isSigned != 0 ? wos_snorm(v, bits) : wos_unorm(v, bits);
}

// Xenos vertex formats (VertexFormat): 8_8_8_8 6, 2_10_10_10 7, 10_11_11 16,
// 11_11_10 17, 16_16 25, 16_16_16_16 26, 16_16_FLOAT 31, 16_16_16_16_FLOAT 32,
// 32 33, 32_32 34, 32_32_32_32 35, 32_FLOAT 36, 32_32_FLOAT 37,
// 32_32_32_32_FLOAT 38, 32_32_32_FLOAT 57. After the endian swap the first
// component sits in the low bits of the dword (for 8888 the low byte), as on the
// console: 8in32 data comes out as (y, x, w, z), which the shader swizzles back.
float4 wos_vfetch(uint fetchConstant, float indexValue, uint stride, int offset, uint format,
                  uint isSigned, uint isInteger, int expAdjust, uint isIndexRounded)
{
    uint d0 = wos_fetch_dword(fetchConstant * 2);
    uint d1 = wos_fetch_dword(fetchConstant * 2 + 1);
    uint base = d0 & 0x1FFFFFFCu;
    uint endian = d1 & 3u;
    int index = isIndexRounded != 0 ? int(round(indexValue)) : int(floor(indexValue));
    uint address = base + uint(index * int(stride) + offset) * 4u;

    uint w0 = wos_swap(g_Shared.Load(address), endian);
    float4 r = float4(0.0, 0.0, 0.0, 1.0);
    switch (format)
    {
    case 6:
        r = float4(wos_component(w0 & 0xFF, 8, isSigned, isInteger), wos_component((w0 >> 8) & 0xFF, 8, isSigned, isInteger),
                   wos_component((w0 >> 16) & 0xFF, 8, isSigned, isInteger), wos_component(w0 >> 24, 8, isSigned, isInteger));
        break;
    case 7:
        r = float4(wos_component(w0 & 0x3FF, 10, isSigned, isInteger), wos_component((w0 >> 10) & 0x3FF, 10, isSigned, isInteger),
                   wos_component((w0 >> 20) & 0x3FF, 10, isSigned, isInteger), wos_component(w0 >> 30, 2, isSigned, isInteger));
        break;
    case 16:
        r = float4(wos_component(w0 & 0x3FF, 10, isSigned, isInteger), wos_component((w0 >> 10) & 0x7FF, 11, isSigned, isInteger),
                   wos_component(w0 >> 21, 11, isSigned, isInteger), 1.0);
        break;
    case 17:
        r = float4(wos_component(w0 & 0x7FF, 11, isSigned, isInteger), wos_component((w0 >> 11) & 0x7FF, 11, isSigned, isInteger),
                   wos_component(w0 >> 22, 10, isSigned, isInteger), 1.0);
        break;
    case 25:
        r = float4(wos_component(w0 & 0xFFFF, 16, isSigned, isInteger), wos_component(w0 >> 16, 16, isSigned, isInteger), 0.0, 1.0);
        break;
    case 26:
    {
        uint w1 = wos_swap(g_Shared.Load(address + 4), endian);
        r = float4(wos_component(w0 & 0xFFFF, 16, isSigned, isInteger), wos_component(w0 >> 16, 16, isSigned, isInteger),
                   wos_component(w1 & 0xFFFF, 16, isSigned, isInteger), wos_component(w1 >> 16, 16, isSigned, isInteger));
        break;
    }
    case 31:
        r = float4(f16tof32(w0 & 0xFFFF), f16tof32(w0 >> 16), 0.0, 1.0);
        break;
    case 32:
    {
        uint w1 = wos_swap(g_Shared.Load(address + 4), endian);
        r = float4(f16tof32(w0 & 0xFFFF), f16tof32(w0 >> 16), f16tof32(w1 & 0xFFFF), f16tof32(w1 >> 16));
        break;
    }
    case 33:
        r = float4(isSigned != 0 ? float(int(w0)) : float(w0), 0.0, 0.0, 1.0);
        break;
    case 36:
        r = float4(asfloat(w0), 0.0, 0.0, 1.0);
        break;
    case 34:
    case 37:
    {
        uint w1 = wos_swap(g_Shared.Load(address + 4), endian);
        r = format == 37 ? float4(asfloat(w0), asfloat(w1), 0.0, 1.0)
                         : float4(float(w0), float(w1), 0.0, 1.0);
        break;
    }
    case 35:
    case 38:
    case 57:
    {
        uint w1 = wos_swap(g_Shared.Load(address + 4), endian);
        uint w2 = wos_swap(g_Shared.Load(address + 8), endian);
        uint w3 = format == 57 ? 0x3F800000u : wos_swap(g_Shared.Load(address + 12), endian);
        r = format == 35 ? float4(float(w0), float(w1), float(w2), float(w3))
                         : float4(asfloat(w0), asfloat(w1), asfloat(w2), asfloat(w3));
        break;
    }
    }
    if (expAdjust != 0 && isInteger == 0) r *= exp2(float(expAdjust));
    return r;
}

// ---- Textures ----------------------------------------------------------------
float4 tfetch1D(uint tex, uint samp, float texCoord)
{
    return g_Texture1D[tex].Sample(g_Sampler[samp], texCoord);
}

// The size the game gave the texture, from its fetch constant: one resolved from
// a target drawn larger has more texels than that.
uint2 wos_dimensions(uint tex)
{
    uint v = wos_fetch_dword(tex * 6 + 2);
    return uint2(v & 0x1FFFu, (v >> 13) & 0x1FFFu) + 1u;
}

// Texel coordinates (tx_coord_denorm) as normalised ones. The small bias keeps
// point sampling on the texel named when the division rounds down.
float wos_texels1D(uint tex, float c)
{
    uint w;
    g_Texture1D[tex].GetDimensions(w);
    return (c + 1.0 / 256.0) / float(w);
}

float2 wos_texels2D(uint tex, float2 c)
{
    return (c + 1.0 / 256.0) / float2(wos_dimensions(tex));
}

float3 wos_texels3D(uint tex, float3 c)
{
    uint3 d;
    g_Texture3D[tex].GetDimensions(d.x, d.y, d.z);
    return (c + 1.0 / 256.0) / float3(d);
}

float4 tfetch2D(uint tex, uint samp, float2 texCoord, float2 offset)
{
    Texture2D<float4> t = g_Texture2D[tex];
    return t.Sample(g_Sampler[samp], texCoord + offset / float2(wos_dimensions(tex)));
}

float4 tfetch2DBicubic(uint tex, uint samp, float2 texCoord, float2 offset)
{
    return tfetch2D(tex, samp, texCoord, offset);
}

float getWeights1D(uint tex, uint samp, float texCoord)
{
    uint w;
    g_Texture1D[tex].GetDimensions(w);
    return isnan(texCoord) ? 0.0 : frac(texCoord * float(w) - 0.5);
}

float2 getWeights2D(uint tex, uint samp, float2 texCoord, float2 offset)
{
    return select(isnan(texCoord), 0.0, frac(texCoord * float2(wos_dimensions(tex)) + offset - 0.5));
}

float4 tfetch3D(uint tex, uint samp, float3 texCoord)
{
    return g_Texture3D[tex].Sample(g_Sampler[samp], texCoord);
}

struct CubeMapData
{
    float3 cubeMapDirections[2];
    uint cubeMapIndex;
};

float4 tfetchCube(uint tex, uint samp, float3 texCoord, inout CubeMapData cubeMapData)
{
    return g_TextureCube[tex].Sample(g_Sampler[samp], cubeMapData.cubeMapDirections[uint(texCoord.z) & 1]);
}

// ---- ALU helpers -------------------------------------------------------------
float4 cube(float4 value, inout CubeMapData cubeMapData)
{
    uint index = cubeMapData.cubeMapIndex & 1;
    cubeMapData.cubeMapDirections[index] = value.xyz;
    ++cubeMapData.cubeMapIndex;
    return float4(0.0, 0.0, 0.0, index);
}

float4 dst(float4 src0, float4 src1)
{
    return float4(1.0, src0.y * src1.y, src0.z, src1.w);
}

float4 max4(float4 src0)
{
    return max(max(src0.x, src0.y), max(src0.z, src0.w));
}

#endif
