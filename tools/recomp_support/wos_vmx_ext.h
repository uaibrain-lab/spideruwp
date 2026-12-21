// SPDX-License-Identifier: MIT
// VMX128 instructions that XenonRecomp leaves as __builtin_debugtrap():
// vpkd3d128 / vupkd3d128 (Direct3D data packing) and vrfip128 (round toward
// +infinity). scripts/recompile_pipeline.py copies this header next to the
// generated code and rewrites each trap into a call. Written from the public
// description of the instructions (Xbox 360 __vpkd3d/__vupkd3d intrinsics and
// Xenia's documentation of the packing modes); game-agnostic.
//
// XenonRecomp keeps vector registers in host lane order: PowerPC word i
// (x = 0 ... w = 3) is u32[3 - i].
#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace wos_vmx {

inline std::uint16_t float_to_half(float f) {
  std::uint32_t x;
  std::memcpy(&x, &f, 4);
  const std::uint32_t sign = (x >> 16) & 0x8000u;
  const std::int32_t exp = static_cast<std::int32_t>((x >> 23) & 0xFF) - 127 + 15;
  std::uint32_t mant = x & 0x7FFFFFu;
  if (((x >> 23) & 0xFF) == 0xFF) return static_cast<std::uint16_t>(sign | 0x7C00u | (mant ? 0x200u : 0));
  if (exp >= 31) return static_cast<std::uint16_t>(sign | 0x7C00u);
  if (exp <= 0) {
    if (exp < -10) return static_cast<std::uint16_t>(sign);
    mant |= 0x800000u;
    const int shift = 14 - exp;
    std::uint32_t h = mant >> shift;
    const std::uint32_t rem = mant & ((1u << shift) - 1), half = 1u << (shift - 1);
    if (rem > half || (rem == half && (h & 1))) ++h;
    return static_cast<std::uint16_t>(sign | h);
  }
  std::uint32_t h = (static_cast<std::uint32_t>(exp) << 10) | (mant >> 13);
  const std::uint32_t rem = mant & 0x1FFFu;
  if (rem > 0x1000u || (rem == 0x1000u && (h & 1))) ++h;  // may carry into the exponent: fine
  return static_cast<std::uint16_t>(sign | h);
}

inline float half_to_float(std::uint16_t h) {
  const std::uint32_t sign = static_cast<std::uint32_t>(h & 0x8000u) << 16;
  std::uint32_t exp = (h >> 10) & 0x1Fu, mant = h & 0x3FFu, x;
  if (exp == 0) {
    if (mant == 0) {
      x = sign;
    } else {
      exp = 127 - 15 + 1;
      while (!(mant & 0x400u)) {
        mant <<= 1;
        --exp;
      }
      x = sign | (exp << 23) | ((mant & 0x3FFu) << 13);
    }
  } else if (exp == 31) {
    x = sign | 0x7F800000u | (mant << 13);
  } else {
    x = sign | ((exp + 127 - 15) << 23) | (mant << 13);
  }
  float f;
  std::memcpy(&f, &x, 4);
  return f;
}

inline float word_f(const PPCVRegister& v, int i) { return v.f32[3 - i]; }
inline std::uint32_t word_u(const PPCVRegister& v, int i) { return v.u32[3 - i]; }
inline void set_u(PPCVRegister& v, int i, std::uint32_t x) { v.u32[3 - i] = x; }
inline void set_f(PPCVRegister& v, int i, float x) { v.f32[3 - i] = x; }

inline float clamp01(float f) { return f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f); }

// Packs vb by type into a 128-bit value whose result sits in its low words
// (w for 32-bit results, z:w for 64-bit ones), as the hardware does.
inline PPCVRegister pack(const PPCVRegister& vb, unsigned type) {
  PPCVRegister p{};
  const float x = word_f(vb, 0), y = word_f(vb, 1), z = word_f(vb, 2), w = word_f(vb, 3);
  auto norm16 = [](float f) {
    f = f < -1.0f ? -1.0f : (f > 1.0f ? 1.0f : f);
    return static_cast<std::uint32_t>(static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lrint(f * 32767.0f))));
  };
  switch (type) {
    case 0: {  // D3DCOLOR: x,y,z,w in [0,1] -> A8R8G8B8 with A = w, R = x
      auto b = [](float f) { return static_cast<std::uint32_t>(std::lrint(clamp01(f) * 255.0f)); };
      set_u(p, 3, (b(w) << 24) | (b(x) << 16) | (b(y) << 8) | b(z));
      break;
    }
    case 1:  // NORMSHORT2
      set_u(p, 3, (norm16(x) << 16) | norm16(y));
      break;
    case 2: {  // NORMPACKED32 2_10_10_10 (w_z_y_x)
      auto n10 = [](float f) {
        f = f < -1.0f ? -1.0f : (f > 1.0f ? 1.0f : f);
        return static_cast<std::uint32_t>(std::lrint(f * 511.0f)) & 0x3FFu;
      };
      const std::uint32_t a = static_cast<std::uint32_t>(std::lrint(clamp01(w) * 3.0f)) & 3u;
      set_u(p, 3, (a << 30) | (n10(z) << 20) | (n10(y) << 10) | n10(x));
      break;
    }
    case 3:  // FLOAT16_2
      set_u(p, 3, (static_cast<std::uint32_t>(float_to_half(x)) << 16) | float_to_half(y));
      break;
    case 4:  // NORMSHORT4
      set_u(p, 2, (norm16(x) << 16) | norm16(y));
      set_u(p, 3, (norm16(z) << 16) | norm16(w));
      break;
    case 5:  // FLOAT16_4
      set_u(p, 2, (static_cast<std::uint32_t>(float_to_half(x)) << 16) | float_to_half(y));
      set_u(p, 3, (static_cast<std::uint32_t>(float_to_half(z)) << 16) | float_to_half(w));
      break;
    default:  // 6: NORMPACKED64 4_20_20_20; not seen yet, leave zero
      break;
  }
  return p;
}

// vpkd3d128 vd, vb, type, pack, shift: pack vb and merge the 32-bit (pack 1)
// or 64-bit (pack 2/3) result into vd. With pack 1 the result lands in word
// 3 - shift (shift 3 = x); with pack 2/3 and shift < 3 the two result words
// land in words 2 - shift and 3 - shift; shift 3 moves only one word (the
// result's w for pack 2, its z for pack 3) into vd's x.
inline void vpkd3d128(PPCVRegister& vd, const PPCVRegister& vb, unsigned type, unsigned pk,
                      unsigned shift) {
  const PPCVRegister p = pack(vb, type);
  PPCVRegister r = vd;
  if (pk == 1) {
    set_u(r, 3 - static_cast<int>(shift & 3), word_u(p, 3));
  } else if (pk == 2 || pk == 3) {
    if (shift < 3) {
      set_u(r, 2 - static_cast<int>(shift), word_u(p, 2));
      set_u(r, 3 - static_cast<int>(shift), word_u(p, 3));
    } else {
      set_u(r, 0, word_u(p, pk == 2 ? 3 : 2));
    }
  }
  vd = r;
}

// vupkd3d128 vd, vb, imm: unpack by type = imm >> 2.
inline void vupkd3d128(PPCVRegister& vd, const PPCVRegister& vb, unsigned imm) {
  PPCVRegister r{};
  switch (imm >> 2) {
    case 0: {  // D3DCOLOR -> floats in [0,1] (x = R, y = G, z = B, w = A)
      const std::uint32_t c = word_u(vb, 3);
      set_f(r, 0, ((c >> 16) & 0xFF) / 255.0f);
      set_f(r, 1, ((c >> 8) & 0xFF) / 255.0f);
      set_f(r, 2, (c & 0xFF) / 255.0f);
      set_f(r, 3, ((c >> 24) & 0xFF) / 255.0f);
      break;
    }
    case 3: {  // FLOAT16_2 -> (x, y, 0, 1)
      const std::uint32_t h = word_u(vb, 3);
      set_f(r, 0, half_to_float(static_cast<std::uint16_t>(h >> 16)));
      set_f(r, 1, half_to_float(static_cast<std::uint16_t>(h)));
      set_f(r, 2, 0.0f);
      set_f(r, 3, 1.0f);
      break;
    }
    case 5: {  // FLOAT16_4
      const std::uint32_t a = word_u(vb, 2), b = word_u(vb, 3);
      set_f(r, 0, half_to_float(static_cast<std::uint16_t>(a >> 16)));
      set_f(r, 1, half_to_float(static_cast<std::uint16_t>(a)));
      set_f(r, 2, half_to_float(static_cast<std::uint16_t>(b >> 16)));
      set_f(r, 3, half_to_float(static_cast<std::uint16_t>(b)));
      break;
    }
    default:  // other types not seen yet: zero
      break;
  }
  vd = r;
}

// vrfip128 vd, vb: round each float toward +infinity.
inline void vrfip128(PPCVRegister& vd, const PPCVRegister& vb) {
  for (int i = 0; i < 4; ++i) vd.f32[i] = std::ceil(vb.f32[i]);
}

// Instructions XenonRecomp drops without emitting any code. All are
// element-wise, so host lane order does not matter.
inline std::uint32_t all_or_none(const PPCVRegister& r) {
  const std::uint32_t a = r.u32[0] & r.u32[1] & r.u32[2] & r.u32[3];
  const std::uint32_t o = r.u32[0] | r.u32[1] | r.u32[2] | r.u32[3];
  return (a == 0xFFFFFFFFu ? 2u : 0u) | (o == 0 ? 1u : 0u);
}
// Record form: CR6 = all-true / -, none-true, 0 (VMX compare semantics).
template <class CR>
inline void set_cr6(CR& cr, const PPCVRegister& r) {
  const std::uint32_t f = all_or_none(r);
  cr.lt = (f & 2u) ? 1 : 0;
  cr.gt = 0;
  cr.eq = (f & 1u) ? 1 : 0;
  cr.so = 0;
}
inline void vcmpgtsw(PPCVRegister& vd, const PPCVRegister& va, const PPCVRegister& vb) {
  PPCVRegister r;
  for (int i = 0; i < 4; ++i) r.u32[i] = va.s32[i] > vb.s32[i] ? 0xFFFFFFFFu : 0u;
  vd = r;
}
inline void vcmpgtsh(PPCVRegister& vd, const PPCVRegister& va, const PPCVRegister& vb) {
  PPCVRegister r;
  for (int i = 0; i < 8; ++i) r.u16[i] = va.s16[i] > vb.s16[i] ? 0xFFFFu : 0u;
  vd = r;
}
inline void vslh(PPCVRegister& vd, const PPCVRegister& va, const PPCVRegister& vb) {
  PPCVRegister r;
  for (int i = 0; i < 8; ++i) r.u16[i] = static_cast<std::uint16_t>(va.u16[i] << (vb.u16[i] & 15));
  vd = r;
}
inline void vsrh(PPCVRegister& vd, const PPCVRegister& va, const PPCVRegister& vb) {
  PPCVRegister r;
  for (int i = 0; i < 8; ++i) r.u16[i] = static_cast<std::uint16_t>(va.u16[i] >> (vb.u16[i] & 15));
  vd = r;
}
inline void vsrah(PPCVRegister& vd, const PPCVRegister& va, const PPCVRegister& vb) {
  PPCVRegister r;
  for (int i = 0; i < 8; ++i) r.s16[i] = static_cast<std::int16_t>(va.s16[i] >> (vb.u16[i] & 15));
  vd = r;
}
// vsel: bits of vc pick vb, clear bits pick va.
inline void vsel(PPCVRegister& vd, const PPCVRegister& va, const PPCVRegister& vb, const PPCVRegister& vc) {
  PPCVRegister r;
  for (int i = 0; i < 2; ++i) r.u64[i] = (va.u64[i] & ~vc.u64[i]) | (vb.u64[i] & vc.u64[i]);
  vd = r;
}
inline void vspltish(PPCVRegister& vd, int simm) {
  for (int i = 0; i < 8; ++i) vd.s16[i] = static_cast<std::int16_t>(simm);
}
inline void vnor(PPCVRegister& vd, const PPCVRegister& va, const PPCVRegister& vb) {
  PPCVRegister r;
  for (int i = 0; i < 2; ++i) r.u64[i] = ~(va.u64[i] | vb.u64[i]);
  vd = r;
}
// vcfpuxws: float * 2^uimm to unsigned word, saturating (NaN -> 0).
inline void vcfpuxws(PPCVRegister& vd, const PPCVRegister& vb, unsigned uimm) {
  PPCVRegister r;
  for (int i = 0; i < 4; ++i) {
    const double f = std::ldexp(static_cast<double>(vb.f32[i]), static_cast<int>(uimm));
    r.u32[i] = !(f > 0.0) ? 0u : (f >= 4294967295.0 ? 0xFFFFFFFFu : static_cast<std::uint32_t>(f));
  }
  vd = r;
}

// Memory barriers. XenonRecomp emits nothing for lwsync/sync/eieio, so the
// C++ compiler may move guest loads and stores across them; producer/consumer
// queues between guest threads then read slots before they are written (seen
// in the game's Direct3D command-buffer worker). x86 keeps stores in order and
// loads in order, so lwsync only has to stop the compiler; sync also orders a
// store before a later load.
inline void lwsync() { std::atomic_signal_fence(std::memory_order_seq_cst); }
inline void sync() { std::atomic_thread_fence(std::memory_order_seq_cst); }

}  // namespace wos_vmx
