#include "recomp_dispatch.hpp"
#include "guest_memory.hpp"
#include <cassert>
#ifdef NDEBUG
#error Runtime regression tests require assertions enabled
#endif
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
    // A duplicate late in a generated batch must not register earlier entries.
    const Mapping duplicate_batch[] = {
        {0x82002000u, increment}, {0x82001000u, increment}
    };
    rejected = false;
    try { dispatch.register_mappings(duplicate_batch, 2); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected && !dispatch.contains(0x82002000u) && dispatch.size() == 1);
    const Mapping malformed_batch[] = {
        {0x82002000u, increment}, {0x82003000u, nullptr}
    };
    rejected = false;
    try { dispatch.register_mappings(malformed_batch, 2); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected && !dispatch.contains(0x82002000u));
    const Mapping repeated_batch[] = {
        {0x82002000u, increment}, {0x82002000u, increment}
    };
    rejected = false;
    try { dispatch.register_mappings(repeated_batch, 2); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected && !dispatch.contains(0x82002000u));
    // An early sentinel must not silently drop a subsequent generated function. 
    const Mapping premature_sentinel[] = { 
        {0x82004000u, increment}, {0, nullptr}, {0x82005000u, increment} 
    }; 
    rejected = false; 
    try { dispatch.register_mappings(premature_sentinel, 3); } 
    catch (const std::invalid_argument&) { rejected = true; } 
    assert(rejected && !dispatch.contains(0x82004000u) && !dispatch.contains(0x82005000u));
    // Address zero is reserved for the generated-table sentinel, never callable.
    rejected = false;
    try { dispatch.register_function(0u, increment); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected && !dispatch.contains(0u));
    const Mapping zero_callable[] = {{0x82006000u, increment}, {0u, increment}};
    rejected = false;
    try { dispatch.register_mappings(zero_callable, 2); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected && !dispatch.contains(0x82006000u) && dispatch.size() == 1);
    // Duplicate sentinels are malformed; reject without partial publication.
    const Mapping duplicate_sentinel[] = {
        {0x82007000u, increment}, {0, nullptr}, {0, nullptr}
    };
    rejected = false;
    try { dispatch.register_mappings(duplicate_sentinel, 3); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected && !dispatch.contains(0x82007000u) && dispatch.size() == 1);
    const Mapping good_batch[] = {{0x82002000u, increment}, {0, nullptr}};
    dispatch.register_mappings(good_batch, 2);
    assert(dispatch.size() == 2 && dispatch.contains(0x82002000u));
    dispatch.execute(0x82002000u, ctx, backing.data());
    assert(ctx.r3 == 3);
    std::cout << "RECOMP_DISPATCH_TEST_OK\n";
}
