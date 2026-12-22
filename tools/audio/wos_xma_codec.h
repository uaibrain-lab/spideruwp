/* SPDX-License-Identifier: MIT */
/* XMA frames to float samples (wos_xma_codec.c). */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
typedef struct WosXma WosXma;
WosXma* wos_xma_open(int channels, int sample_rate);
void wos_xma_close(WosXma*);
/* Forgets the previous frame, whose second half overlaps the next one. */
void wos_xma_reset(WosXma*);
/* `bits`: one frame from its 15-bit length on, starting at bit 0, with at least
 * 64 bytes readable after it. Writes 512 samples per channel (`right` is
 * unused in mono). Returns 0 when the frame is broken. */
int wos_xma_frame(WosXma*, const unsigned char* bits, int bit_count, float* left, float* right);
#ifdef __cplusplus
}
#endif
