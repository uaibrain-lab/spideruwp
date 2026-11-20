#include "import_resolver.h"
#include <cstdlib>
#include <iostream>
#include <vector>
static std::uint64_t implemented(const std::uint64_t* args, std::size_t count) {
    return count && args ? args[0] + 1 : 0;
}
static void check(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}
int main() {
    wos::ImportResolver resolver;
    check(!resolver.covers({}), "empty requirements cannot imply coverage");
    check(!resolver.register_implementation("xboxkrnl.exe", 1, nullptr), "null function");
    check(!resolver.register_implementation("../xam.xex", 1, implemented), "path traversal");
    check(!resolver.register_implementation("xam/xex", 1, implemented), "slash");
    check(resolver.register_implementation("XboxKrnl.EXE", 42, implemented), "registration");
    check(!resolver.register_implementation("xboxkrnl.exe", 42, implemented), "case-insensitive duplicate");
    check(resolver.resolve("XBOXKRNL.EXE", 42) == implemented, "resolve by ordinal");
    check(resolver.resolve("xboxkrnl.exe", 43) == nullptr, "unknown ordinal fail closed");
    check(resolver.resolve("xam.xex", 42) == nullptr, "wrong library fail closed");
    check(resolver.covers({{"xboxkrnl.exe", 42}}), "verified requirement");
    check(!resolver.covers({{"xboxkrnl.exe", 42}, {"xam.xex", 3}}), "partial coverage");
    const std::uint64_t arg = 7;
    check(resolver.resolve("xboxkrnl.exe", 42)(&arg, 1) == 8, "actual dispatch");
    check(!resolver.register_batch({}), "empty batch must fail");
    check(!resolver.register_batch({{"xam.xex", 1, implemented},
                                    {"xam.xex", 1, implemented}}),
          "duplicate within batch rejected");
    check(resolver.implemented_count() == 1, "duplicate batch atomicity");
    check(!resolver.register_batch({{"xam.xex", 1, implemented},
                                    {"xboxkrnl.exe", 42, implemented}}),
          "existing ordinal collision rejected");
    check(resolver.resolve("xam.xex", 1) == nullptr, "collision batch atomicity");
    check(!resolver.register_batch({{"xam.xex", 1, implemented},
                                    {"bad/path", 2, implemented}}),
          "invalid library rejects whole batch");
    check(resolver.resolve("xam.xex", 1) == nullptr, "invalid batch atomicity");
    check(resolver.register_batch({{"XAM.XEX", 1, implemented},
                                   {"xam.xex", 2, implemented}}),
          "valid multi-binding batch");
    check(resolver.resolve("xam.xex", 1) == implemented &&
          resolver.resolve("xam.xex", 2) == implemented, "batch resolution");
    const auto missing = resolver.missing_imports({{"XBOXKRNL.EXE", 42},
        {"XAM.XEX", 7}, {"xam.xex", 7}, {"xam.xex", 8}, {"bad/path", 1}, {"bad/path", 1}});
    check(missing.size() == 3, "valid and invalid missing ordinals deduplicated");
    check(missing[0] == wos::ImportKey{"xam.xex", 7}, "first missing ordinal");
    check(missing[1] == wos::ImportKey{"xam.xex", 8}, "second missing ordinal");
    check(missing[2] == wos::ImportKey{"bad/path", 1}, "invalid library remains missing");
    check(!resolver.covers({{"xam.xex", 1}, {"bad/path", 1}}), "invalid import cannot pass coverage");
    check(!resolver.freeze_if_complete({}), "empty manifest cannot freeze");
    check(!resolver.frozen(), "empty manifest leaves registry mutable");
    check(!resolver.freeze_if_complete({{"xboxkrnl.exe", 42}, {"xam.xex", 9}}),
          "missing ordinal blocks freeze");
    check(!resolver.frozen(), "incomplete manifest leaves registry mutable");
    check(!resolver.freeze_if_complete({{"xam.xex", 1}, {"bad/path", 1}}),
          "invalid library blocks freeze");
    check(!resolver.freeze_if_complete({{"XBOXKRNL.EXE", 42}, {"xboxkrnl.exe", 42}}),
          "case-folded duplicate manifest entries rejected");
    check(!resolver.frozen(), "duplicate manifest must not freeze");
    check(resolver.freeze_if_complete({{"XBOXKRNL.EXE", 42},
                                      {"xam.xex", 1}, {"xam.xex", 2}}),
          "complete manifest freezes registry");
    check(!resolver.freeze_if_complete({{"xam.xex", 1}}),
          "repeated freeze request rejected");
    check(resolver.frozen(), "frozen state");
    check(!resolver.register_implementation("xam.xex", 3, implemented), "immutable after freeze");
    check(resolver.implemented_count() == 3, "registered count");
    check(!resolver.register_batch({{"xam.xex", 3, implemented}}), "batch frozen");
    std::cout << "WOS_IMPORT_RESOLVER_TEST_OK\n";
}
