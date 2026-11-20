#pragma once
// Portable, fail-closed ordinal resolver for an eventual generated PPC guest.
// This registry does not implement xboxkrnl/xam calls and never treats a stub as coverage.
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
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
    struct Binding {
        std::string library;
        std::uint16_t ordinal;
        ImportFunction function;
    };
    // Validate the entire generated import binding set before publication.
    // Failure must never expose a partially registered guest API table.
    bool register_batch(const std::vector<Binding>& bindings) {
        if (frozen_ || bindings.empty()) return false;
        std::unordered_set<ImportKey, ImportKeyHash> pending;
        std::vector<std::pair<ImportKey, ImportFunction>> validated;
        validated.reserve(bindings.size());
        for (const auto& binding : bindings) {
            std::string name;
            if (!binding.function || !canonical_library(binding.library, name)) return false;
            ImportKey key{std::move(name), binding.ordinal};
            if (functions_.count(key) || !pending.insert(key).second) return false;
            validated.emplace_back(std::move(key), binding.function);
        }
        auto next = functions_;
        next.reserve(next.size() + validated.size());
        for (const auto& entry : validated) next.emplace(entry.first, entry.second);
        functions_.swap(next);
        return true;
    }
    bool register_implementation(const std::string& library, std::uint16_t ordinal, ImportFunction fn) {
        std::string name;
        if (!fn || !canonical_library(library, name) || frozen_) return false;
        return functions_.emplace(ImportKey{std::move(name), ordinal}, fn).second;
    }
    // Once the guest starts, the registry is immutable.
    void freeze() { frozen_ = true; }
    // Gate for generated import manifests: never freeze a partial or empty set.
    // The caller must supply the independently extracted complete manifest.
    bool freeze_if_complete(const std::vector<ImportKey>& required) {
        if (frozen_ || required.empty()) return false;
        std::unordered_set<ImportKey, ImportKeyHash> unique;
        for (const auto& item : required) {
            std::string normalized;
            if (!canonical_library(item.library, normalized)) return false;
            ImportKey key{std::move(normalized), item.ordinal};
            // A repeated entry cannot count as independent manifest evidence.
            if (!unique.insert(key).second || functions_.find(key) == functions_.end())
                return false;
        }
        frozen_ = true;
        return true;
    }
    bool frozen() const { return frozen_; }
    ImportFunction resolve(const std::string& library, std::uint16_t ordinal) const {
        std::string name;
        if (!canonical_library(library, name)) return nullptr;
        const auto it = functions_.find(ImportKey{std::move(name), ordinal});
        return it == functions_.end() ? nullptr : it->second;
    }
    std::size_t implemented_count() const { return functions_.size(); }
    // Report missing imports in input order, deduplicated after case normalization.
    // An invalid library is always missing; do not silently discard it.
    std::vector<ImportKey> missing_imports(const std::vector<ImportKey>& required) const {
        std::vector<ImportKey> missing;
        std::unordered_set<ImportKey, ImportKeyHash> seen;
        for (const auto& item : required) {
            std::string normalized;
            if (!canonical_library(item.library, normalized)) {
                if (seen.insert(item).second) missing.push_back(item);
                continue;
            }
            ImportKey key{std::move(normalized), item.ordinal};
            if (seen.insert(key).second && functions_.find(key) == functions_.end())
                missing.push_back(std::move(key));
        }
        return missing;
    }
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
