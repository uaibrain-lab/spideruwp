#include "guest_memory.hpp"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <stdexcept>
int main() {
    wos::GuestMemory mem(0x82000000u, 4096);
    mem.write32(0x82000000u, 0x12345678u);
    assert(mem.read8(0x82000000u) == 0x12);
    assert(mem.read16(0x82000000u) == 0x1234);
    assert(mem.read32(0x82000000u) == 0x12345678u);
    mem.write64(0x82000008u, 0x0123456789abcdefULL);
    assert(mem.read64(0x82000008u) == 0x0123456789abcdefULL);
    const std::uint8_t payload[] = {0xaa, 0xbb, 0xcc};
    mem.copy_in(0x82000020u, payload, sizeof(payload));
    assert(mem.read16(0x82000020u) == 0xaabbu);
    bool caught = false;
    try { mem.read32(0x82000fffu); } catch (const std::out_of_range&) { caught = true; }
    assert(caught);
    caught = false;
    try { wos::GuestMemory bad(0xfffffff0u, 4096); } catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
    caught = false;
    try { mem.copy_in(0x82000000u, nullptr, 1); } catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
    std::cout << "GUEST_MEMORY_TEST_OK\n";
}
