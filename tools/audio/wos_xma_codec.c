/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 *
 * One XMA frame at a time out of FFmpeg's WMA Pro decoder. FFmpeg's own XMA
 * entry point takes whole streams of packets; the game drives the console's
 * hardware decoder frame by frame, with loops and buffer changes in between.
 * Built with the FFmpeg sources (tools/audio/build_xma_codec.sh), of which this
 * file includes one: hence its licence. Nothing of FFmpeg is kept in this repository.
 */
#include "libavcodec/wmaprodec.c"

#include "wos_xma_codec.h"

struct WosXma {
  AVCodecContext avctx;
  WMAProDecodeCtx dec;
};

WosXma* wos_xma_open(int channels, int sample_rate) {
  static const uint8_t extradata[34] = {0};
  WosXma* x = av_mallocz(sizeof *x + AV_INPUT_BUFFER_PADDING_SIZE);
  if (!x) return NULL;
  av_log_set_level(AV_LOG_QUIET);
  x->avctx.codec_id = AV_CODEC_ID_XMA2;
  x->avctx.extradata = (uint8_t*)extradata; /* zeros of the XMA2WAVEFORMATEX size: nothing is read from it */
  x->avctx.extradata_size = sizeof extradata;
  x->avctx.sample_rate = sample_rate;
  x->avctx.ch_layout.nb_channels = channels;
  if (decode_init(&x->dec, &x->avctx, 0) < 0) {
    decode_end(&x->dec);
    av_free(x);
    return NULL;
  }
  x->dec.skip_frame = 0;
  return x;
}

void wos_xma_close(WosXma* x) {
  if (!x) return;
  decode_end(&x->dec);
  av_free(x);
}

void wos_xma_reset(WosXma* x) {
  for (int i = 0; i < x->dec.nb_channels; i++)
    memset(x->dec.channel[i].out, 0, sizeof x->dec.channel[i].out);
  for (int i = 0; i < x->dec.nb_channels; i++) x->dec.channel[i].prev_block_len = x->dec.samples_per_frame;
  x->dec.packet_loss = 0;
}

int wos_xma_frame(WosXma* x, const unsigned char* bits, int bit_count, float* left, float* right) {
  WMAProDecodeCtx* s = &x->dec;
  AVFrame frame = {0};
  uint8_t* planes[2] = {(uint8_t*)left, (uint8_t*)right};
  int got = 0;
  frame.extended_data = planes;
  s->packet_loss = 0;
  s->skip_frame = 0;
  s->frame_offset = 0;
  s->num_saved_bits = bit_count;
  s->buf_bit_size = bit_count;
  if (init_get_bits(&s->gb, bits, bit_count) < 0) return 0;
  decode_frame(s, &frame, &got);
  return got;
}
