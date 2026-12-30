/* A separate, bounded demux read leaves the current webOS decoder and source
 * buffer running while we confirm HDR10+ for this session. */
enum { HDR10PLUS_RANGE_CHUNK = 512 * 1024, HDR10PLUS_PROBE_BUDGET = 12 * 1024 * 1024 };
typedef struct {
  const char *url, *headers;
  volatile int *cancel;
  uint64_t deadline;
  int64_t position, total, cached_at;
  long cached;
  int remaining;
  char *data;
} NvHdr10PlusProbe;

static int hdr10plus_probe_stopped(void *opaque) {
  const NvHdr10PlusProbe *probe = opaque;
  return __atomic_load_n(probe->cancel, __ATOMIC_RELAXED) ||
         clock_ns(CLOCK_MONOTONIC) >= probe->deadline;
}

static int hdr10plus_probe_read(void *opaque, uint8_t *dst, int size) {
  NvHdr10PlusProbe *p = opaque;
  if (hdr10plus_probe_stopped(p)) return AVERROR_EXIT;
  if (p->total >= 0 && p->position >= p->total) return AVERROR_EOF;
  if (!p->data || p->position < p->cached_at || p->position - p->cached_at >= p->cached) {
    if (p->remaining <= 0 || p->position > INT64_MAX - HDR10PLUS_RANGE_CHUNK) return AVERROR(EIO);
    const int amount = p->remaining < HDR10PLUS_RANGE_CHUNK ? p->remaining : HDR10PLUS_RANGE_CHUNK;
    int64_t end = p->position + amount - 1, total = -1;
    if (p->total >= 0 && end >= p->total) end = p->total - 1;
    int status = 0;
    volatile int urgent = 2;
    free(p->data);
    p->data = rede_baixar_trecho64_vigiado(p->url, p->headers, p->position, end, &p->cached, &total,
                                         &status, p->cancel, NULL, NULL, &urgent, 1500, NULL);
    if (!p->data || status != 206 || p->cached <= 0 || p->cached > end - p->position + 1 ||
        (p->total >= 0 && total != p->total)) return AVERROR(EIO);
    p->total = total;
    p->remaining -= (int)p->cached;
    p->cached_at = p->position;
  }
  const long offset = (long)(p->position - p->cached_at);
  if (size > p->cached - offset) size = (int)(p->cached - offset);
  memcpy(dst, p->data + offset, (size_t)size);
  p->position += size;
  return size;
}

static int64_t hdr10plus_probe_seek(void *opaque, int64_t offset, int whence) {
  NvHdr10PlusProbe *p = opaque;
  if (whence == AVSEEK_SIZE) return p->total >= 0 ? p->total : AVERROR(ENOSYS);
  whence &= ~AVSEEK_FORCE;
  int64_t base = 0;
  if (whence == SEEK_CUR) base = p->position;
  else if (whence == SEEK_END && p->total >= 0) base = p->total;
  else if (whence != SEEK_SET) return AVERROR(EINVAL);
  if (offset > INT64_MAX - base || offset < -base) return AVERROR(EINVAL);
  p->position = base + offset;
  return p->position;
}

int dts_engine_probe_hdr10plus(const char *url, const char *headers, volatile int *cancel) {
  if (!url || !url[0] || !cancel) return 0;
  NvHdr10PlusProbe probe = {
    .url = url, .headers = headers, .cancel = cancel, .total = -1,
    .deadline = clock_ns(CLOCK_MONOTONIC) + UINT64_C(8000000000),
    .remaining = HDR10PLUS_PROBE_BUDGET,
  };
  AVFormatContext *fmt = avformat_alloc_context();
  uint8_t *buffer = av_malloc(32768);
  if (!fmt || !buffer) { avformat_free_context(fmt); av_free(buffer); return 0; }
  AVIOContext *io = avio_alloc_context(buffer, 32768, 0, &probe, hdr10plus_probe_read,
                                     NULL, hdr10plus_probe_seek);
  if (!io) { avformat_free_context(fmt); av_free(buffer); return 0; }
  fmt->pb = io;
  fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
  fmt->interrupt_callback = (AVIOInterruptCB){hdr10plus_probe_stopped, &probe};
  AVDictionary *opts = NULL;
  av_dict_set(&opts, "format_whitelist", "matroska,webm,mov", 0);
  av_dict_set(&opts, "probesize", "1048576", 0);
  av_dict_set(&opts, "analyzeduration", "700000", 0);
  int result = 0;
  const char *detail = "container or stream information unavailable";
  if (avformat_open_input(&fmt, NULL, NULL, &opts) >= 0 && avformat_find_stream_info(fmt, NULL) >= 0) {
    const int video = nv_hdr10plus_track(fmt);
    NvHdr10PlusState state = {0};
    result = video >= 0 && !hdr10plus_probe_stopped(&probe) && nv_hdr10plus_prime(fmt, video, &state);
    detail = video < 0 ? "incompatible HEVC track or HDR color information" :
             result ? "HDR10+ metadata and RPU confirmed" : "HDR10+ metadata and RPU not confirmed";
  }
  if (!__atomic_load_n(cancel, __ATOMIC_RELAXED)) {
    if (clock_ns(CLOCK_MONOTONIC) >= probe.deadline) detail = "time limit reached";
    printf("[hdr10plus-dv81] probe result=%d: %s\n", result, detail);
    fflush(stdout);
  }
  av_dict_free(&opts);
  avformat_close_input(&fmt);
  av_freep(&io->buffer);
  avio_context_free(&io);
  free(probe.data);
  return result;
}
