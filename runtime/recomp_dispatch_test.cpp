#include "recomp_dispatch.hpp"
#include "guest_memory.hpp"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

struct FakePPCContext { std::uint32_t r3 = 0; };
static void increment(FakePPCContext& ctx, std::uint8_t* base) {
    wos::GuestMemory mem(0x82000000u, base, 64);
    mem.write32(0x82000004u, mem.read32(0x82000004u) + 1);
    ctx.r3 = mem.read32(0x82000004u);
}
int main() {
    std::vector<std::uint8_t> backing(64);
    wos::RecompDispatch<FakePPCContext> dispatch;
    using Mapping = wos::RecompDispatch<FakePPCContext>::Mapping;
    const Mapping mappings[] = {{0x82001000u, increment}, {0, nullptr}};
    dispatch.register_mappings(mappings, 2);
    assert(dispatch.size() == 1 && dispatch.contains(0x82001000u));
    FakePPCContext ctx;
    dispatch.execute(0x82001000u, ctx, backing.data());
    dispatch.execute(0x82001000u, ctx, backing.data());
    assert(ctx.r3 == 2 && backing[7] == 2);
    bool rejected = false;
    try { dispatch.execute(0x82001004u, ctx, backing.data()); }
    catch (const std::out_of_range&) { rejected = true; }
    assert(rejected);
    rejected = false;
    try { dispatch.register_function(0x82001000u, increment); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    rejected = false;
    try { dispatch.register_function(0x82001001u, increment); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    rejected = false;
    try { dispatch.execute(0x82001000u, ctx, nullptr); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    std::cout << "RECOMP_DISPATCH_TEST_OK\n";
}
