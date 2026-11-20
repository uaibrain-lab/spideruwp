// SPDX-License-Identifier: MIT
// Native Windows SDK integration test; use a disposable file in the runner's temp folder.
// Not an Xbox test, not a security test for untrusted directory ancestry.
#include "windows_durable_stage.h"
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
constexpr std::array<std::uint8_t, 32> kAbcDigest{{
    0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
    0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad
}};
void require(bool value, int line) {
    if (!value) { std::fprintf(stderr,"DURABLE_STAGE_VERIFY_FAIL line=%d\n",line); std::exit(1); }
}
#define REQUIRE(expr) require((expr), __LINE__)

std::wstring unique_path(const wchar_t* extension) {
    wchar_t root[MAX_PATH + 1]{};
    const DWORD length = GetTempPathW(MAX_PATH, root);
    REQUIRE(length > 0 && length < MAX_PATH);
    return std::wstring(root) + L"uwp-upload-verified-" +
           std::to_wstring(GetCurrentProcessId()) + L"-" +
           std::to_wstring(GetTickCount64()) + extension;
}
}
int main() {
    using lan_upload::DurableStage;
    const std::wstring good = unique_path(L"-ok.stage");
    const std::wstring bad = unique_path(L"-bad.stage");
    const std::wstring legacy = unique_path(L"-legacy.stage");
    {
        DurableStage stage;
        REQUIRE(stage.create_new(good));
        REQUIRE(!stage.verified_for_promotion());
        REQUIRE(stage.append(0, "a", 1));
        REQUIRE(!stage.verify_and_close(3, kAbcDigest));
        REQUIRE(!stage.poisoned()); // Incomplete transfer remains appendable.
        REQUIRE(stage.append(1, "bc", 2));
        REQUIRE(stage.verify_and_close(3, kAbcDigest));
        REQUIRE(stage.verified_for_promotion());
        REQUIRE(!stage.append(3, "x", 1));
    }
    {
        DurableStage stage;
        REQUIRE(!stage.create_new(good)); // Refuse overwriting a pre-existing file.
    }
    {
        DurableStage stage;
        REQUIRE(stage.create_new(bad));
        REQUIRE(stage.append(0, "abd", 3));
        REQUIRE(!stage.verify_and_close(3, kAbcDigest));
        REQUIRE(stage.poisoned());
        REQUIRE(!stage.verified_for_promotion());
        REQUIRE(!stage.append(3, "x", 1));
    }
    {
        DurableStage stage;
        REQUIRE(stage.create_new(legacy));
        REQUIRE(stage.append(0, "abc", 3));
        REQUIRE(stage.flush_and_close(3));
        // Legacy close without a trusted expected digest cannot authorize promotion.
        REQUIRE(!stage.verified_for_promotion());
    }
    REQUIRE(DeleteFileW(good.c_str()) != 0);
    REQUIRE(DeleteFileW(bad.c_str()) != 0);
    REQUIRE(DeleteFileW(legacy.c_str()) != 0);
    std::puts("DURABLE_STAGE_VERIFY_OK");
}
