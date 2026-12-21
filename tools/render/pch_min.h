// SPDX-License-Identifier: MIT
// Minimal stand-in for XenosRecomp's pch.h: what shader_recompiler.cpp needs.
#pragma once
#include <bit>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <unordered_map>
#include <type_traits>
#include <fmt/core.h>
template<typename T>
static T byteSwap(T value)
{
    if constexpr (sizeof(T) == 1) return value;
    else if constexpr (sizeof(T) == 2) return static_cast<T>(__builtin_bswap16(static_cast<uint16_t>(value)));
    else if constexpr (sizeof(T) == 4) return static_cast<T>(__builtin_bswap32(static_cast<uint32_t>(value)));
    else return static_cast<T>(__builtin_bswap64(static_cast<uint64_t>(value)));
}
template<typename T>
struct be
{
    T value;
    T get() const { if constexpr (std::is_enum_v<T>) return T(byteSwap(std::underlying_type_t<T>(value))); else return byteSwap(value); }
    operator T() const { return get(); }
};
