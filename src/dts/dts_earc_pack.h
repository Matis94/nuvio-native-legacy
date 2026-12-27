#ifndef NV_DTS_EARC_PACK_H
#define NV_DTS_EARC_PACK_H

#include "dts_media.h"
#include <libavformat/avformat.h>
#include <libavutil/intreadwrite.h>
#include <libavutil/mem.h>
#include <libavutil/opt.h>
#include <stdlib.h>
#include <string.h>

/* The HDMI audio carrier is produced by FFmpeg without decoding the source.
 * LG's mixer and clock integration are separate, based on Redgrave961's
 * webOS design in https://github.com/xbmc/xbmc/pull/30556. */
typedef struct {
  AVFormatContext *mux;
  int codec, rate, size, waiting;
  int64_t next_pts;
  uint8_t burst[65536];
} DtsEarcPack;

static int dts_earc_write(void *opaque, const uint8_t *bytes, int size) {
  DtsEarcPack *p = opaque;
  if (size < 0 || size > (int)sizeof p->burst - p->size) return AVERROR(ENOSPC);
  memcpy(p->burst + p->size, bytes, size);
  p->size += size;
  return size;
}

static void dts_earc_pack_free(DtsEarcPack **ptr) {
  DtsEarcPack *p = *ptr;
  if (!p) return;
  if (p->mux && p->mux->pb) {
    av_freep(&p->mux->pb->buffer);
    avio_context_free(&p->mux->pb);
  }
  avformat_free_context(p->mux);
  free(p);
  *ptr = NULL;
}

static DtsEarcPack *dts_earc_pack_open(const AVCodecParameters *par, int codec) {
  DtsEarcPack *p = calloc(1, sizeof *p);
  if (!p) return NULL;
  p->codec = codec;
  p->rate = codec == DTS_EARC_TRUEHD && par->sample_rate % 44100 == 0 ? 176400 : 192000;
  p->next_pts = AV_NOPTS_VALUE;
  if (avformat_alloc_output_context2(&p->mux, NULL, "spdif", NULL) < 0 || !p->mux) goto fail;
  AVStream *stream = avformat_new_stream(p->mux, NULL);
  if (!stream || avcodec_parameters_copy(stream->codecpar, par) < 0) goto fail;
  stream->time_base = (AVRational){1, par->sample_rate};
  p->mux->flags |= AVFMT_FLAG_CUSTOM_IO;
  uint8_t *buffer = av_malloc(4096);
  if (!buffer) goto fail;
  p->mux->pb = avio_alloc_context(buffer, 4096, 1, p, NULL, dts_earc_write, NULL);
  if (!p->mux->pb) { av_free(buffer); goto fail; }
  if (codec == DTS_EARC_DTSHD_MA &&
      (av_opt_set_int(p->mux->priv_data, "dtshd_rate", 768000, 0) < 0 ||
       av_opt_set_int(p->mux->priv_data, "dtshd_fallback_time", 0, 0) < 0)) goto fail;
  if (avformat_write_header(p->mux, NULL) < 0) goto fail;
  return p;
fail:
  dts_earc_pack_free(&p);
  return NULL;
}

static int dts_earc_whole_burst(const DtsEarcPack *p, int input_size) {
  if (p->size < 8 || AV_RL32(p->burst) != 0x4e1ff872) return 0;
  const unsigned type = AV_RL16(p->burst + 4) & 0x1f;
  if (p->codec == DTS_EARC_TRUEHD) return type == 0x16 && p->size == 61440;
  /* FFmpeg can wrap a core in an HD burst when the whole frame does not
   * fit. Its embedded payload size must match the source access unit. */
  return type == 0x11 && p->size >= 20 && AV_RL16(p->burst + 18) == input_size;
}

static int dts_earc_pack_frame(DtsEarcPack *p, const AVPacket *input, int64_t pts, DtsFrame *f) {
  if (p->codec == DTS_EARC_TRUEHD && p->next_pts == AV_NOPTS_VALUE &&
      (input->size < 10 || AV_RB32(input->data + 4) != 0xf8726fba)) {
    return ++p->waiting < 1200 ? 0 : AVERROR_INVALIDDATA;
  }

  p->size = 0;
  AVPacket packet = *input;
  packet.stream_index = 0;
  packet.pts = packet.dts = AV_NOPTS_VALUE;
  packet.duration = 0;
  int result = av_write_frame(p->mux, &packet);
  avio_flush(p->mux->pb);
  if (result < 0 || p->mux->pb->error < 0) return AVERROR_INVALIDDATA;
  if (p->next_pts == AV_NOPTS_VALUE) p->next_pts = pts;
  if (!p->size) return 0;
  if (!dts_earc_whole_burst(p, input->size)) return AVERROR_INVALIDDATA;
  f->data = p->burst;
  f->size = p->size;
  f->pts_ns = p->codec == DTS_EARC_TRUEHD ? p->next_pts : pts;
  f->dts_ns = f->pts_ns;
  f->duration_ns = (int64_t)p->size * 1000000000 / (p->rate * 16);
  p->next_pts = f->pts_ns + f->duration_ns;
  return 1;
}
#endif
