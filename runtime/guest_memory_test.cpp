#include "guest_memory.hpp"
#include <cassert>
#ifdef NDEBUG
#error Runtime regression tests require assertions enabled
#endif
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>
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
    std::uint8_t out[3] = {};
    mem.copy_out(0x82000020u, out, sizeof(out));
    assert(out[0] == 0xaa && out[1] == 0xbb && out[2] == 0xcc);
    bool caught = false;
    try { mem.read32(0x82000fffu); } catch (const std::out_of_range&) { caught = true; }
    assert(caught);
    caught = false;
    try { wos::GuestMemory bad(0xfffffff0u, 4096); } catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
    caught = false;
    try { mem.copy_in(0x82000000u, nullptr, 1); } catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
    caught = false;
    try { mem.copy_out(0x82000000u, nullptr, 1); } catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
    // A huge transfer length must be rejected before pointer arithmetic.
    caught = false;
    try { mem.copy_in(0x82000001u, nullptr, std::numeric_limits<std::size_t>::max()); }
    catch (const std::out_of_range&) { caught = true; }
    assert(caught);
    caught = false;
    try { mem.copy_out(0x82000001u, nullptr, std::numeric_limits<std::size_t>::max()); }
    catch (const std::out_of_range&) { caught = true; }
    assert(caught);
    std::vector<std::uint8_t> external(128, 0);
    wos::GuestMemory borrowed(0x90000000u, external.data(), external.size());
    assert(borrowed.data() == external.data());
    borrowed.write32(0x90000004u, 0xdeadbeefu);
    assert(external[4] == 0xde && external[7] == 0xef);
    external[4] = 0x42;
    assert(borrowed.read8(0x90000004u) == 0x42);
    const std::uint8_t overlap[] = {1, 2, 3, 4, 5};
    borrowed.copy_in(0x90000010u, overlap, sizeof(overlap));
    borrowed.copy_in(0x90000011u, borrowed.data() + 0x10, 4);
    assert(borrowed.read8(0x90000011u) == 1);
    assert(borrowed.read8(0x90000014u) == 4);
    caught = false;
    try { wos::GuestMemory invalid(0, nullptr, 128); } catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
    // Last address in the 32-bit guest address space is valid for one byte.
    std::uint8_t edge_bytes[16] = {};
    wos::GuestMemory edge(0xfffffff0u, edge_bytes, sizeof(edge_bytes));
    edge.write8(0xffffffffu, 0x5au);
    assert(edge.read8(0xffffffffu) == 0x5au);
    caught = false;
    try { edge.read16(0xffffffffu); } catch (const std::out_of_range&) { caught = true; }
    assert(caught);
    caught = false;
    try { edge.copy_out(0xffffffffu, out, 2); } catch (const std::out_of_range&) { caught = true; }
    assert(caught);
    // The adapter must translate into the existing backing, never allocate RAM.
    assert(borrowed.translate(0x90000004u, 4) == external.data() + 4);
    const wos::GuestMemory& const_borrowed = borrowed;
    assert(const_borrowed.translate(0x90000004u, 4) == external.data() + 4);
    borrowed.translate(0x90000080u, 0); // valid one-past-end empty span
    caught = false;
    try { borrowed.translate(0x9000007fu, 2); }
    catch (const std::out_of_range&) { caught = true; }
    assert(caught);
    caught = false;
    try { const_borrowed.translate(0x90000001u, std::numeric_limits<std::size_t>::max()); }
    catch (const std::out_of_range&) { caught = true; }
    assert(caught);
    assert(edge.translate(0xffffffffu, 1) == edge_bytes + 15);
    caught = false;
    try { edge.translate(0xffffffffu, 2); }
    catch (const std::out_of_range&) { caught = true; }
    assert(caught);
    std::cout << "GUEST_MEMORY_TEST_OK\n";
}
