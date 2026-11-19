#pragma once
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace wos {
// Host-side PowerPC big-endian memory adapter; not a full Xbox 360 MMU.
class GuestMemory {
public:
    explicit GuestMemory(std::uint32_t base, std::size_t size)
        : base_(base), bytes_(size, 0) {
        if (size == 0 || size > UINT32_MAX ||
            static_cast<std::uint64_t>(base) + size > (std::uint64_t{1} << 32))
            throw std::invalid_argument("invalid guest address range");
    }
    std::uint32_t base() const noexcept { return base_; }
    std::size_t size() const noexcept { return bytes_.size(); }
    std::uint8_t read8(std::uint32_t addr) const { return bytes_[offset(addr, 1)]; }
    void write8(std::uint32_t addr, std::uint8_t value) { bytes_[offset(addr, 1)] = value; }
    std::uint16_t read16(std::uint32_t addr) const { return static_cast<std::uint16_t>(read_be(addr, 2)); }
    std::uint32_t read32(std::uint32_t addr) const { return static_cast<std::uint32_t>(read_be(addr, 4)); }
    std::uint64_t read64(std::uint32_t addr) const { return read_be(addr, 8); }
    void write16(std::uint32_t addr, std::uint16_t value) { write_be(addr, value, 2); }
    void write32(std::uint32_t addr, std::uint32_t value) { write_be(addr, value, 4); }
    void write64(std::uint32_t addr, std::uint64_t value) { write_be(addr, value, 8); }
    void copy_in(std::uint32_t addr, const std::uint8_t* src, std::size_t length) {
        const auto i = offset(addr, length);
        if (length && !src) throw std::invalid_argument("null source");
        for (std::size_t n = 0; n < length; ++n) bytes_[i + n] = src[n];
    }
private:
    std::size_t offset(std::uint32_t addr, std::size_t length) const {
        if (addr < base_ || static_cast<std::uint64_t>(addr) - base_ + length > bytes_.size())
            throw std::out_of_range("guest memory access out of bounds");
        return static_cast<std::size_t>(addr - base_);
    }
    std::uint64_t read_be(std::uint32_t addr, std::size_t width) const {
        auto i = offset(addr, width);
        std::uint64_t result = 0;
        for (std::size_t n = 0; n < width; ++n) result = (result << 8) | bytes_[i + n];
        return result;
    }
    void write_be(std::uint32_t addr, std::uint64_t value, std::size_t width) {
        auto i = offset(addr, width);
        for (std::size_t n = 0; n < width; ++n) {
            bytes_[i + width - 1 - n] = static_cast<std::uint8_t>(value);
            value >>= 8;
        }
    }
    std::uint32_t base_;
    std::vector<std::uint8_t> bytes_;
};
} // namespace wos
