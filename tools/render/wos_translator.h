// SPDX-License-Identifier: MIT
// Xenos microcode to DXIL inside the running game: XenosRecomp's recompiler and
// Microsoft's shader compiler (dxcompiler.dll, which the host loads). Built apart
// from the game (build_translator.sh) because XenosRecomp and XenonUtils define
// helpers of the same names.
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// dxc_create_instance: DxcCreateInstance of dxcompiler.dll. interp: the
// interpolator count, and above it 1 + the register of the pixel position;
// bit 30: the variant for draws without alpha test.
// Returns the DXIL (free it with wos_translator_free) or NULL, with the reason
// in `error`. Threads may call it at the same time.
void* wos_translate_shader(void* dxc_create_instance, int pixel, const uint8_t* code, size_t code_size,
                           uint32_t interp, size_t* size, char* error, size_t error_size);
void wos_translator_free(void* dxil);
#ifdef __cplusplus
}
#endif
