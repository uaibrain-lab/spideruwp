// SPDX-License-Identifier: MIT
// Force-included before the generated code (see CMakeLists.txt) so that the
// stores and loads XenonRecomp marks as MMIO go through the probe's GPU
// register model instead of plain guest memory.
#pragma once
#include <cstdint>

std::uint32_t wos_mmio_load32(std::uint8_t* base, std::uint32_t address);
void wos_mmio_store32(std::uint8_t* base, std::uint32_t address, std::uint32_t value);

#define PPC_MM_LOAD_U32(x) wos_mmio_load32(base, static_cast<std::uint32_t>(x))
#define PPC_MM_STORE_U32(x, y) \
  wos_mmio_store32(base, static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y))
