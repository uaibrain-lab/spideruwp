// SPDX-License-Identifier: MIT
// Shared by the generated import stubs and boot_probe_main.cpp.
#pragma once
struct PPCContext;
extern const char* const kWosImportNames[];
extern const unsigned kWosImportCount;
// Records the call, sets r3 = 0 and returns; aborts the probe when the
// call budget is exhausted (see boot_probe_main.cpp).
void wos_import_called(unsigned index, PPCContext& ctx, unsigned char* base);
// Implemented imports (kernel_min.cpp) note their first use with this, and
// end the probe with wos_kernel_fatal when the game takes a fatal path.
void wos_kernel_trace(const char* name);
[[noreturn]] void wos_kernel_fatal(const char* name, unsigned code, unsigned long long lr);
