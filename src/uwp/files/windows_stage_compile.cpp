// SPDX-License-Identifier: MIT
// Compile-only probe: instantiate the real verified stage path under MSVC/UWP.
// Does not open files, transfer data or execute a game.
#include "windows_durable_stage.h"
#include <array>
#include <cstdint>

int uwp_verified_stage_build_probe() noexcept {
    lan_upload::DurableStage stage;
    const std::array<std::uint8_t, 32> untrusted_placeholder{};
    // This is guaranteed to return false with no open handle. The call still
    // forces MSVC/WindowsStore to compile the same-handle verification method.
    return stage.verify_and_close(1, untrusted_placeholder) ||
           stage.verified_for_promotion();
}
