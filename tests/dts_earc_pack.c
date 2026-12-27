#include "dts/dts_earc_pack.h"

#include <assert.h>
#include <stdio.h>

static int read_sample(void *opaque, uint8_t *buffer, int count) {
  FILE *file = opaque;
  size_t got = fread(buffer, 1, (size_t)count, file);
  if (got) return (int)got;
  return ferror(file) ? AVERROR(EIO) : AVERROR_EOF;
}

int main(int argc, char **argv) {
  assert(argc == 2);
  FILE *file = fopen(argv[1], "rb");
  AVFormatContext *fmt = avformat_alloc_context();
  uint8_t *buffer = av_malloc(4096);
  assert(file && fmt && buffer);
  /* The webOS FFmpeg build has no file protocol. Feed its demuxer through
   * custom AVIO, the same interface used by the application's range reader. */
  AVIOContext *io = avio_alloc_context(buffer, 4096, 0, file, read_sample, NULL, NULL);
  assert(io);
  fmt->pb = io;
  fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
  assert(avformat_open_input(&fmt, NULL, av_find_input_format("matroska"), NULL) == 0);
  assert(avformat_find_stream_info(fmt, NULL) >= 0);
  assert(fmt->nb_streams == 1);
  AVStream *stream = fmt->streams[0];
  assert(stream->codecpar->codec_id == AV_CODEC_ID_TRUEHD);
  DtsEarcPack *pack = dts_earc_pack_open(stream->codecpar, DTS_EARC_TRUEHD);
  AVPacket *pkt = av_packet_alloc();
  assert(pack && pkt);

  unsigned bursts = 0;
  int64_t previous = -1;
  while (av_read_frame(fmt, pkt) >= 0) {
    DtsFrame f = {0};
    assert(pkt->pts >= 0);
    int rc = dts_earc_pack_frame(pack, pkt, av_rescale_q(pkt->pts, stream->time_base,
                                                      (AVRational){1, 1000000000}), &f);
    assert(rc >= 0);
    if (rc) {
      assert(f.size == 61440 && f.duration_ns == 20000000);
      assert(previous < 0 || f.pts_ns - previous == f.duration_ns);
      previous = f.pts_ns;
      ++bursts;
    }
    av_packet_unref(pkt);
  }
  assert(bursts >= 3);

  /* DTS-HD preamble alone is insufficient: FFmpeg may omit the extension. */
  pack->codec = DTS_EARC_DTSHD_MA;
  pack->size = 32;
  AV_WL32(pack->burst, 0x4e1ff872);
  AV_WL16(pack->burst + 4, 0x11);
  AV_WL16(pack->burst + 18, 8);
  assert(!dts_earc_whole_burst(pack, 16));
  AV_WL16(pack->burst + 18, 16);
  assert(dts_earc_whole_burst(pack, 16));

  av_packet_free(&pkt);
  dts_earc_pack_free(&pack);
  avformat_close_input(&fmt);
  av_freep(&io->buffer);
  avio_context_free(&io);
  fclose(file);
  puts("TrueHD MAT timing and DTS-HD core fallback detection passed");
  return 0;
}
