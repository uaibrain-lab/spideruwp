#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace wos {
// Host-side PowerPC big-endian memory adapter; not a full Xbox 360 MMU.
// Borrowed backing avoids a second guest-memory allocation in a future runtime.
class GuestMemory {
public:
    explicit GuestMemory(std::uint32_t base, std::size_t size)
        : base_(base), owned_(checked_size(base, size), 0), data_(owned_.data()), size_(size) {}
    GuestMemory(std::uint32_t base, std::uint8_t* backing, std::size_t size)
        : base_(base), data_(backing), size_(checked_size(base, size)) {
        if (!backing) throw std::invalid_argument("null guest memory backing");
    }
    GuestMemory(const GuestMemory&) = delete;
    GuestMemory& operator=(const GuestMemory&) = delete;
    GuestMemory(GuestMemory&&) = delete;
    GuestMemory& operator=(GuestMemory&&) = delete;
    std::uint32_t base() const noexcept { return base_; }
    std::size_t size() const noexcept { return size_; }
    std::uint8_t* data() noexcept { return data_; }
    const std::uint8_t* data() const noexcept { return data_; }
    // Checked guest-address translation for native runtime adapters. The returned
    // pointer is borrowed; callers must not retain it past the backing lifetime.
    // This does not implement PPC page permissions or virtual-memory mapping.
    std::uint8_t* translate(std::uint32_t addr, std::size_t length) {
        return data_ + offset(addr, length);
    }
    const std::uint8_t* translate(std::uint32_t addr, std::size_t length) const {
        return data_ + offset(addr, length);
    }
    std::uint8_t read8(std::uint32_t addr) const { return data_[offset(addr, 1)]; }
    void write8(std::uint32_t addr, std::uint8_t value) { data_[offset(addr, 1)] = value; }
    std::uint16_t read16(std::uint32_t addr) const { return static_cast<std::uint16_t>(read_be(addr, 2)); }
    std::uint32_t read32(std::uint32_t addr) const { return static_cast<std::uint32_t>(read_be(addr, 4)); }
    std::uint64_t read64(std::uint32_t addr) const { return read_be(addr, 8); }
    void write16(std::uint32_t addr, std::uint16_t value) { write_be(addr, value, 2); }
    void write32(std::uint32_t addr, std::uint32_t value) { write_be(addr, value, 4); }
    void write64(std::uint32_t addr, std::uint64_t value) { write_be(addr, value, 8); }
    void copy_in(std::uint32_t addr, const std::uint8_t* src, std::size_t length) {
        const auto i = offset(addr, length);
        if (length && !src) throw std::invalid_argument("null source");
        if (length) std::memmove(data_ + i, src, length);
    }
    void copy_out(std::uint32_t addr, std::uint8_t* dst, std::size_t length) const {
        const auto i = offset(addr, length);
        if (length && !dst) throw std::invalid_argument("null destination");
        if (length) std::memmove(dst, data_ + i, length);
    }
private:
    static std::size_t checked_size(std::uint32_t base, std::size_t size) {
        if (size == 0 || size > UINT32_MAX ||
            static_cast<std::uint64_t>(base) + size > (std::uint64_t{1} << 32))
            throw std::invalid_argument("invalid guest address range");
        return size;
    }
    std::size_t offset(std::uint32_t addr, std::size_t length) const {
        if (addr < base_) throw std::out_of_range("guest memory access out of bounds");
        const auto delta = static_cast<std::size_t>(addr - base_);
        // Subtraction avoids overflowing when length is SIZE_MAX.
        if (delta > size_ || length > size_ - delta)
            throw std::out_of_range("guest memory access out of bounds");
        return delta;
    }
    std::uint64_t read_be(std::uint32_t addr, std::size_t width) const {
        auto i = offset(addr, width);
        std::uint64_t result = 0;
        for (std::size_t n = 0; n < width; ++n) result = (result << 8) | data_[i + n];
        return result;
    }
    void write_be(std::uint32_t addr, std::uint64_t value, std::size_t width) {
        auto i = offset(addr, width);
        for (std::size_t n = 0; n < width; ++n) {
            data_[i + width - 1 - n] = static_cast<std::uint8_t>(value);
            value >>= 8;
        }
    }
    std::uint32_t base_;
    std::vector<std::uint8_t> owned_;
    std::uint8_t* data_;
    std::size_t size_;
};
} // namespace wos
