#pragma once
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <unordered_map>

namespace wos {
// ReXGlue-compatible native function signature: void(PPCContext&, uint8_t*).
// This is a host-side smoke-test dispatcher, NOT a replacement for ReXGlue's
// production function table, virtual memory or thread scheduler.
template <typename PPCContext>
class RecompDispatch {
public:
    using Function = void (*)(PPCContext&, std::uint8_t*);

    void register_function(std::uint32_t guest_address, Function function) {
        if ((guest_address & 3u) != 0 || !function)
            throw std::invalid_argument("invalid PPC function mapping");
        if (!functions_.emplace(guest_address, function).second)
            throw std::invalid_argument("duplicate PPC function mapping");
    }

    // Accepts the zero-address sentinel used by generated mapping arrays.
    struct Mapping {
        std::uint32_t guest_address;
        Function function;
    };
    void register_mappings(const Mapping* mappings, std::size_t count) {
        if (!mappings && count) throw std::invalid_argument("null mappings");
        for (std::size_t i = 0; i < count; ++i) {
            if (mappings[i].guest_address == 0 && mappings[i].function == nullptr)
                return;
            register_function(mappings[i].guest_address, mappings[i].function);
        }
    }
    bool contains(std::uint32_t address) const noexcept {
        return functions_.find(address) != functions_.end();
    }
    std::size_t size() const noexcept { return functions_.size(); }

    void execute(std::uint32_t guest_address, PPCContext& context, std::uint8_t* base) const {
        if (!base) throw std::invalid_argument("null guest memory base");
        const auto it = functions_.find(guest_address);
        if (it == functions_.end()) throw std::out_of_range("unmapped PPC function");
        it->second(context, base);
    }
private:
    std::unordered_map<std::uint32_t, Function> functions_;
};
} // namespace wos
