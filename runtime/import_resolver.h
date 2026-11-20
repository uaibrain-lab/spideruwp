#pragma once
// Portable, fail-closed ordinal resolver for an eventual generated PPC guest.
// This registry does not implement xboxkrnl/xam calls and never treats a stub as coverage.
#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace wos {
using ImportFunction = std::uint64_t (*)(const std::uint64_t*, std::size_t);
struct ImportKey {
    std::string library;
    std::uint16_t ordinal;
    bool operator==(const ImportKey& other) const {
        return library == other.library && ordinal == other.ordinal;
    }
};
struct ImportKeyHash {
    std::size_t operator()(const ImportKey& key) const {
        return std::hash<std::string>{}(key.library) ^ (static_cast<std::size_t>(key.ordinal) << 1);
    }
};
inline bool canonical_library(const std::string& input, std::string& output) {
    if (input.empty() || input.size() > 128) return false;
    output.clear();
    output.reserve(input.size());
    for (unsigned char c : input) {
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c + ('a' - 'A'));
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-'))
            return false;
        output.push_back(static_cast<char>(c));
    }
    return output.find("..") == std::string::npos;
}
class ImportResolver {
public:
    bool register_implementation(const std::string& library, std::uint16_t ordinal, ImportFunction fn) {
        std::string name;
        if (!fn || !canonical_library(library, name) || frozen_) return false;
        return functions_.emplace(ImportKey{std::move(name), ordinal}, fn).second;
    }
    // Once the guest starts, the registry is immutable.
    void freeze() { frozen_ = true; }
    bool frozen() const { return frozen_; }
    ImportFunction resolve(const std::string& library, std::uint16_t ordinal) const {
        std::string name;
        if (!canonical_library(library, name)) return nullptr;
        const auto it = functions_.find(ImportKey{std::move(name), ordinal});
        return it == functions_.end() ? nullptr : it->second;
    }
    std::size_t implemented_count() const { return functions_.size(); }
    bool covers(const std::vector<ImportKey>& required) const {
        if (required.empty()) return false;
        for (const auto& key : required) if (!resolve(key.library, key.ordinal)) return false;
        return true;
    }
private:
    bool frozen_ = false;
    std::unordered_map<ImportKey, ImportFunction, ImportKeyHash> functions_;
};
} // namespace wos
