/* Original adapter; see README.md for pinned SDK/firmware ABI and ownership contract. */
#include "adapter.h"
extern "C" {
#include "js.h"
#ifdef NV_DV_FEL
#include "../dv7.h"
#endif
#ifdef NV_HEVC_SEI_TEST
#include "../hevc_sei.h"
#endif
#include "../dts_picture_diag.h"
#ifdef NV_DTS_PICTURE_DIAG
#include "../dts_video_diag.h"
#endif
}
#include <starfish-media-pipeline/StarfishMediaAPIs.h>
#include <dlfcn.h>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <sstream>
#include <string>
#include <vector>
#ifdef NV_DV_FEL
#include "fel_decoder_probe.h"
#ifdef NV_WEBOS5_BX_FEL_TRIAL
#include "fel_bx_trial.h"
#endif
#endif
#ifdef NV_EARC_TEST
#include "earc_audio.h"
#endif
using SF = StarfishMediaAPIs;
using Callback = void (*)(int, int64_t, const char *, void *);
struct Native {
  void *lib = nullptr;
  void (*ctor)(SF *, const char *) = nullptr;
  void (*dtor)(SF *) = nullptr;
  bool (*load)(SF *, const char *, Callback, void *) = nullptr;
  std::string (*feed)(SF *, const char *) = nullptr;
  bool (*play)(SF *) = nullptr, (*pause)(SF *) = nullptr,
       (*seek)(SF *, const char *) = nullptr, (*eos)(SF *) = nullptr,
       (*unload)(SF *) = nullptr, (*foreground)(SF *) = nullptr;
  const char *(*id)(SF *) = nullptr;
  bool (*volume)(SF *,const char *) = nullptr;
#ifdef NV_DV_FEL
  bool (*render_queue)(SF *, int &) = nullptr;
#endif
  ~Native() { if (lib) dlclose(lib); }
  template<typename T> bool symbol(T &out, const char *name) {
    out = reinterpret_cast<T>(dlsym(lib, name));
    if (!out) fprintf(stderr, "[dts] firmware symbol missing: %s\n", name);
    return out != nullptr;
  }
  bool open() {
    /* RTLD_NODELETE: a sonda abria e fechava a lib a cada video. No webOS 3
     * a 2a sonda da sessao caia (SIGSEGV com pc fora de qualquer modulo,
     * libgobject/libplayerAPIs na pilha; 65SJ800V/OLED55B7P). Suspeita: o
     * dlclose descarregava dependencias dela que o processo nao tinha
     * (GObject, GStreamer e outras; a GLib o video.c ja abre por conta)
     * com fios delas ainda rodando. Carregada uma vez, fica. */
    lib = dlopen("libplayerAPIs.so", RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
    if (!lib) lib = dlopen("libplayerAPIs.so.1", RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
    if (!lib) {
      fprintf(stderr, "[dts] firmware library load failed: %s\n", dlerror());
      return false;
    }
#if _GLIBCXX_USE_CXX11_ABI
    const char *feed_symbol = "_ZN17StarfishMediaAPIs4FeedB5cxx11EPKc";
#else
    const char *feed_symbol = "_ZN17StarfishMediaAPIs4FeedEPKc";
#endif
    seek = reinterpret_cast<decltype(seek)>(dlsym(lib,"_ZN17StarfishMediaAPIs4SeekEPKc")); /* Optional: reload remains available. */
    volume = reinterpret_cast<decltype(volume)>(dlsym(lib,"_ZN17StarfishMediaAPIs9setVolumeEPKc")); /* Optional. */
#ifdef NV_DV_FEL
    render_queue = reinterpret_cast<decltype(render_queue)>(
        dlsym(lib, "_ZN17StarfishMediaAPIs25getVideoRenderQueueLengthERi"));
#endif
    return symbol(ctor,"_ZN17StarfishMediaAPIsC1EPKc") &&
      symbol(dtor,"_ZN17StarfishMediaAPIsD1Ev") &&
      symbol(load,"_ZN17StarfishMediaAPIs4LoadEPKcPFvixS1_PvES2_") &&
      symbol(feed,feed_symbol) && symbol(play,"_ZN17StarfishMediaAPIs4PlayEv") &&
      symbol(pause,"_ZN17StarfishMediaAPIs5PauseEv") &&
      symbol(eos,"_ZN17StarfishMediaAPIs7pushEOSEv") &&
      symbol(unload,"_ZN17StarfishMediaAPIs6UnloadEv") &&
      symbol(id,"_ZN17StarfishMediaAPIs10getMediaIDEv") &&
      symbol(foreground,"_ZN17StarfishMediaAPIs16notifyForegroundEv");
  }
};
static std::string quote(const char *s) {
  std::string r = "\"";
  for (const unsigned char *p = reinterpret_cast<const unsigned char *>(s ? s : ""); *p; ++p) {
    if (*p == '\\' || *p == '"') { r += '\\'; r += char(*p); }
    else if (*p < 32) { char b[7]; snprintf(b,sizeof b,"\\u%04x",*p); r += b; }
    else r += char(*p);
  }
  return r + '"';
}
struct Pipeline {
  Native n; SF *sf = nullptr;
  std::string app, window, media, error;
  std::mutex media_lock;
  void (*event)(void *, const char *) = nullptr; void *user = nullptr;
  std::atomic<bool> seeking{false};
  std::atomic<bool> completed{false}, alive{true}, callback_seen{false};
  /* Accepted controls belong to the worker. Native state callbacks never
   * clear these guards: a late/duplicate callback must not reissue controls. */
  bool loaded = false, want_play = false, play_issued = false, pause_issued = false, poisoned = false;
  bool needs_audio = true, audio_fed = false, video_fed = false, started = false;
  bool backpressure_reported = false;
  uint64_t refused_feeds = 0;
  unsigned play_count = 0, pause_count = 0;
#ifdef NV_DTS_PICTURE_DIAG
  unsigned picture_epoch=1, picture_count=0, picture_logged=0;
  std::string picture_codec;
#endif
#ifdef NV_HEVC_SEI_TEST
  bool hevc_sei=false, sei_logged=false, sei_removed=false, sei_invalid=false, sei_dropped=false;
#endif
#ifdef NV_DV_FEL
  std::atomic<bool> fel_frame_reported{false};
  std::atomic<bool> fel_frame_unconfigured{false};
  uint64_t fel_buffers=0, fel_base=0, fel_el=0, fel_rpu=0, fel_shvc=0;
  uint64_t shvc_display_aus=0, shvc_reference_aus=0;
  FelDecoderProbe fel_probe;
  unsigned fel_trace_id = 0;
  uint64_t fel_trace_start_au = 0;
  FelTraceWindow fel_trace_feed;
  FelTracePacket fel_trace_pending;
  bool fel_trace_ready = false, fel_trace_done = false, fel_trace_needs_anchor = false;
  bool fel_probe_checked = false;
  bool fel_probe_active = false, shvc_enabled = false, shvc_play_logged = false;
#ifdef NV_WEBOS5_BX_FEL_TRIAL
  bool bx_fel_trial = false, bx_base_trial = false;
#endif
  bool shvc_relay_armed = false, shvc_relay_full_logged = false;
  std::chrono::steady_clock::time_point shvc_relay_deadline;
  bool shvc_wait_logged = false, shvc_preroll_full = false;
  std::atomic<bool> fel_diagnostics{false};
  FelPixelCompare fel_pixel_compare;
  std::atomic<unsigned> native_drop_events{0};
  std::atomic<int64_t> native_drop_value{0};
  std::chrono::steady_clock::time_point fel_output_next;
  char fel_renderer_hud[128] = "";
  unsigned fel_pixel_session = 0;
  FelAuBridge::Packet whole_pending;
  uint64_t whole_copied_bytes = 0, whole_reused_bytes = 0;
  static const char *fel_output_mode() { return "C"; }
#endif
#ifdef NV_EARC_TEST
  std::unique_ptr<EarcAudio> earc;
  std::atomic<bool> earc_first_frame{false};
#endif
  std::vector<unsigned char> pending;
  ~Pipeline() {
    alive = false;
#ifdef NV_EARC_TEST
    earc.reset();
#endif
#ifdef NV_DV_FEL
    if (fel_trace_id && fel_trace_feed.buffers < fel_trace_limit)
      fel_trace_feed.summary("feed", fel_trace_id);

#endif
    if (sf) { if (loaded) n.unload(sf); n.dtor(sf); ::operator delete(sf); }
#ifdef NV_DV_FEL
    if (fel_diagnostics) fel_probe.log_output_timestamps(fel_pixel_session, fel_output_mode(), true);
    fel_probe.stop();
#endif
    /* Pending pointer storage survives all native teardown calls. */
  }
};
/* Native UID is an instance identity, not the application identity. App ID
 * belongs in Load.option.appId. Let firmware allocate its own unique UID.
 * Some firmwares do not publish a media ID until Load/preroll. */
static void refresh_media(Pipeline *p) {
  const char *id = p->n.id(p->sf);
  if (!id || !*id) return;
  std::lock_guard<std::mutex> lock(p->media_lock);
  p->media = id;
}
static std::string event_prefix(Pipeline *p) {
  std::lock_guard<std::mutex> lock(p->media_lock);
  return "{\"mediaId\":" + quote(p->media.c_str());
}
static void stage(Pipeline *p, const char *name, const char *detail = "") {
  if (!p->event) return;
  std::string j = event_prefix(p) + ",\"dtsStage\":{\"name\":" + quote(name) +
    ",\"detail\":" + quote(detail) + "}}";
  p->event(p->user,j.c_str());
}
#ifdef NV_DV_FEL
static unsigned next_fel_trace_id() {
  static std::atomic<unsigned> next{1};
  return next.fetch_add(1, std::memory_order_relaxed);
}

/* Observe only the selected FEL session's decoder startup. */
static void fel_probe_progress(Pipeline *p, bool finish = false) {
  if (!p->fel_probe_active) return;
  const bool first_frame = p->fel_frame_reported && !p->fel_probe_checked;
  if (finish || first_frame) {
    p->fel_probe_checked = true;
    char detail[128];
    p->fel_probe.describe(detail, sizeof detail);
    stage(p, "fel-probe", detail);
    if (first_frame) {
#ifdef NV_WEBOS5_BX_FEL_TRIAL
      if (p->bx_fel_trial && p->shvc_relay_armed) {
        stage(p, "fel-bx-ab", p->bx_base_trial ? "BASE: Starfish reported a frame after OMX relay startup"
                                               : "FEL: Starfish reported a frame. EL use unverified");
      } else
#endif
      if (!p->fel_frame_unconfigured && p->fel_probe.decoder_values_match("first-frame")) {
        stage(p, "fel-probe", "GstLXVideoDec verified | shvc-layer=el | dolby-vision-layer=bl");
      } else {
        stage(p, "fel-probe", "SHVC failed: decoder layers not confirmed at first frame");
        p->error = "SHVC/FEL decoder layer configuration was not confirmed before the first frame";
        p->poisoned = true;
      }
    }
    if (finish || p->poisoned) {
      if (p->fel_diagnostics)
        p->fel_probe.log_output_timestamps(p->fel_pixel_session, p->fel_output_mode(), true);
      p->fel_probe.stop();
    } else {
      p->fel_probe.stop_observing();  // Keep the pad probes alive for the selected session.
    }
    p->fel_probe_active = false;
  }
}

static std::string fel_count(bool available, uint64_t value) {
  return available ? std::to_string(value) : "n/a";
}

static void fel_print_pixel_delta(const char *scope, const char *mode, const char *side,
                                  uint64_t pts, const FelPixelDelta &d) {
  if (!d.comparable) return;
  std::printf("[fel-yuv] compare=%s mode=%s side=%s pts_ns=%llu mean=%.2f/%.2f/%.2f max=%u/%u/%u changed=%u/%u/%u of=%u\n",
              scope, mode, side, (unsigned long long)pts,
              double(d.total[0]) / fel_plane_samples, double(d.total[1]) / fel_plane_samples,
              double(d.total[2]) / fel_plane_samples, d.peak[0], d.peak[1], d.peak[2],
              d.changed[0], d.changed[1], d.changed[2], fel_plane_samples);
}

static void fel_report_pixels(Pipeline *p, const FelOutputStats &stats) {
  const char *mode = p->fel_output_mode();
  FelPixelDelta path;
  for (const auto *tap : {&stats.decoder, &stats.renderer}) {
    const bool renderer = tap == &stats.renderer;
    const char *side = renderer ? "renderer" : "dec";
    for (unsigned i = 0; i < tap->pixel_count; ++i) {
      const auto &s = tap->pixels[i];
      std::printf("[fel-yuv] mode=%s side=%s pts_ns=%llu layout=%s Y=%u-%u/%08x U=%u-%u/%08x V=%u-%u/%08x\n",
                  mode, side, (unsigned long long)s.pts, s.layout,
                  s.planes[0].low, s.planes[0].high, unsigned(s.planes[0].hash),
                  s.planes[1].low, s.planes[1].high, unsigned(s.planes[1].hash),
                  s.planes[2].low, s.planes[2].high, unsigned(s.planes[2].hash));
      const auto d = p->fel_pixel_compare.add(renderer, s);
      fel_print_pixel_delta("dec-to-sink", mode, side, s.pts, d);
      if (d.comparable) path = d;
    }
  }
  char detail[128];
  if (path.comparable)
    std::snprintf(detail, sizeof detail, "YUV dec to sink max %u/%u/%u", path.peak[0], path.peak[1], path.peak[2]);
  else
    std::snprintf(detail, sizeof detail, "YUV dec %s | sink %s", stats.decoder.pixel_status, stats.renderer.pixel_status);
  stage(p, "fel-pixels", detail);
}

/* Feed and Play run on the adapter worker. Query the native queue here,
 * outside the firmware callback, and publish at most one sample per second. */
static void fel_output_progress(Pipeline *p) {
  if ((!p->shvc_enabled
#ifdef NV_WEBOS5_BX_FEL_TRIAL
       && !p->bx_base_trial
#endif
      ) || (!p->fel_diagnostics && !p->fel_frame_reported)) return;
  const auto now = std::chrono::steady_clock::now();
  if (now < p->fel_output_next) return;
  p->fel_output_next = now + std::chrono::seconds(1);
  const auto stats = p->fel_probe.output_samples();
  const unsigned events = p->native_drop_events.load(std::memory_order_relaxed);
  const auto dropped = fel_count(stats.sink_stats, stats.dropped);
  char detail[128];
  if (!p->fel_diagnostics) {
    std::snprintf(detail, sizeof detail, "Dropped frames %s | Native drop events %u",
                  stats.sink_stats ? dropped.c_str() : "N/A", events);
    if (std::strcmp(p->fel_renderer_hud, detail)) {
      std::snprintf(p->fel_renderer_hud, sizeof p->fel_renderer_hud, "%s", detail);
      stage(p, "fel-renderer-hud", detail);
    }
    return;
  }
  int queue = -1;
  const bool queue_ok = p->completed && p->n.render_queue && p->n.render_queue(p->sf, queue) && queue >= 0;
  const auto last_event = p->native_drop_value.load(std::memory_order_relaxed);
  const auto &dec = stats.decoder;
  const auto &sink = stats.renderer;
  const auto out = fel_count(dec.pads, dec.buffers);
  const auto in = fel_count(sink.pads, sink.buffers);
  const auto render_q = fel_count(queue_ok, queue_ok ? unsigned(queue) : 0u);
  const auto rendered = fel_count(stats.sink_stats, stats.rendered);
  std::snprintf(detail, sizeof detail, "Dec out %s | Sink in %s | renderQ %s", out.c_str(), in.c_str(), render_q.c_str());
  stage(p, "fel-output", detail);
  std::snprintf(detail, sizeof detail, "Rendered %s | dropped %s | Native drop events %u",
                rendered.c_str(), dropped.c_str(), events);
  stage(p, "fel-renderer", detail);
  std::printf("[fel-out] mode=%s status=%s decPads=%u sinkPads=%u renderQ=%s rendered=%s dropped=%s nativeDropEvents=%u lastDropValue=%s\n",
              p->fel_output_mode(), stats.status, dec.pads, sink.pads,
              render_q.c_str(), rendered.c_str(), dropped.c_str(), events,
              events ? std::to_string(last_event).c_str() : "n/a");
  for (const auto *sample : {&dec, &sink}) {
    if (!sample->pads) continue;
    const auto pts = fel_count(sample->pts != UINT64_MAX, sample->pts);
    const auto luma = sample->y_min < 0 ? std::string("n/a") :
        std::to_string(sample->y_min) + "-" + std::to_string(sample->y_max);
    std::printf("[fel-out] side=%s buffers=%llu gaps=%llu pts_ns=%s caps=%s memory=%s luma=%s pixelRead=%s bytes=%zu meta=%d\n",
                sample == &dec ? "dec" : "renderer", (unsigned long long)sample->buffers,
                (unsigned long long)sample->gaps, pts.c_str(), sample->caps[0] ? sample->caps : "n/a",
                sample->memory[0] ? sample->memory : "n/a", luma.c_str(),
                sample->pixel_status, sample->pixel_bytes, int(sample->video_meta));
  }
  fel_report_pixels(p, stats);
  p->fel_probe.log_output_timestamps(p->fel_pixel_session, p->fel_output_mode());
  if (auto *bridge = p->fel_probe.au_bridge()) {
    const auto m = bridge->take_metrics();
    std::printf("[fel-au] %s perf wrapped=%llu wrappedBytes=%llu copyBytes=%llu retryReuseBytes=%llu queuedBytes=%zu callbacks=%llu bridgeUs=%llu peakUs=%llu\n",
                p->fel_output_mode(), (unsigned long long)m.wrapped, (unsigned long long)m.bytes,
                (unsigned long long)p->whole_copied_bytes, (unsigned long long)p->whole_reused_bytes, m.queued,
                (unsigned long long)m.callbacks, (unsigned long long)m.work_us, (unsigned long long)m.peak_us);
    p->whole_copied_bytes = p->whole_reused_bytes = 0;
  }
  std::fflush(stdout);
}

static bool fel_whole_au_ok(Pipeline *p) {
  if (!p->shvc_enabled) return true;
  const auto *bridge = p->fel_probe.au_bridge();
  const char *why = bridge ? bridge->error() : "whole-AU probe unavailable";
  if (!why) why = p->fel_probe.relay_error();
  if (!why) return true;
  char detail[128];
  std::snprintf(detail, sizeof detail, "SHVC/FEL %s invalid | %s", p->fel_output_mode(), why);
  stage(p, "fel-trace", detail);
  p->error = detail;
  p->poisoned = true;
  return false;
}

static void fel_trace_accepted(Pipeline *p, const DtsFrame *f, size_t size) {
  auto &feed = p->fel_trace_feed;
  if (p->fel_trace_ready) {
    feed.record("feed", p->fel_trace_id, f->pts_ns, size,
                f->flags & DTS_FRAME_SHVC_REFERENCE ? "ref" : "display", f->flags, p->fel_trace_pending);
    p->fel_trace_ready = false;
    if (feed.buffers == fel_trace_limit) feed.summary("feed", p->fel_trace_id);
  }
  const uint64_t count = p->fel_buffers - p->fel_trace_start_au;
  if (p->fel_trace_done || (count != 1 && count != fel_trace_limit && count % 30 != 0)) return;

  const auto sink = p->fel_probe.sink_samples();
  char detail[128];
  std::snprintf(detail,sizeof detail,"Trace #%u | Feed %u | %s %u (%s) | V0=%u V1=%u RPU=%u%s",
                p->fel_trace_id, feed.buffers,
                "decoder",
                sink.window.buffers, sink.status,
                sink.window.total.layer[0].nals, sink.window.total.layer[1].nals,
                sink.window.total.rpu.nals, sink.window.invalid ? " | unreadable" : "");
  stage(p,"fel-trace",detail);
  std::fflush(stdout);
  if (p->fel_probe_checked && (sink.window.buffers >= fel_trace_limit || sink.unavailable))
    p->fel_trace_done = true;
}

/* Count only the exact Annex-B buffers accepted by Starfish. A nonzero
 * HEVC layer ID and an interleaved Dolby EL NAL are distinct observations. */
static void fel_feed_accepted(Pipeline *p, const DtsFrame *f, const std::vector<uint8_t> &packet) {
  const auto *data = packet.data();
  const size_t size = packet.size();
  const bool had_base = p->fel_base != 0, had_el = p->fel_el != 0;
  const bool had_rpu = p->fel_rpu != 0, had_shvc = p->fel_shvc != 0;
  size_t prefix, at = nv_dv7_start(data,size,0,&prefix);
  while (prefix && at + prefix + 2 <= size) {
    const size_t nal = at + prefix;
    const unsigned type = (data[nal] >> 1) & 63;
    const unsigned layer = ((data[nal] & 1) << 5) | (data[nal + 1] >> 3);
    if (type <= 31) {
      if (layer) ++p->fel_shvc;
      else ++p->fel_base;
    } else if (type == 62) ++p->fel_rpu;
    else if (type == 63) ++p->fel_el;
    at = nv_dv7_start(data,size,nal+2,&prefix);
  }
  ++p->fel_buffers;
  if (p->shvc_enabled) {
    const bool reference = f->flags & DTS_FRAME_SHVC_REFERENCE;
    if (reference) ++p->shvc_reference_aus;
    else ++p->shvc_display_aus;
    const bool first_display = !reference && p->shvc_display_aus == 1;
    if (p->fel_buffers <= 5 || first_display || p->fel_buffers % 120 == 0) {
      printf("[fel-shvc] native Feed AU=%llu pts_ns=%lld bytes=%zu shown=%llu ref=%llu\n",
        (unsigned long long)p->fel_buffers,(long long)f->pts_ns,size,
        (unsigned long long)p->shvc_display_aus,(unsigned long long)p->shvc_reference_aus);
      fflush(stdout);
    }
  }
  if (p->shvc_enabled && !p->fel_frame_reported && p->fel_buffers % 120 == 0) {
    char detail[112];
    snprintf(detail,sizeof detail,"SHVC preroll: %llu accepted AUs | decoder configured: %s",
             (unsigned long long)p->fel_buffers,p->fel_probe.decoder_configured() ? "yes" : "pending");
    stage(p,"fel-probe",detail);
  }
  if (p->fel_buffers == 1 || p->fel_buffers % 120 == 0 ||
      (p->shvc_enabled && p->fel_buffers <= 5) ||
      (!had_base && p->fel_base) || (!had_el && p->fel_el) ||
      (!had_rpu && p->fel_rpu) || (!had_shvc && p->fel_shvc)) {
    char detail[128];
    snprintf(detail,sizeof detail,"Feed OK: %llu | VCL0=%llu EL63=%llu RPU62=%llu VCL>0=%llu",
      (unsigned long long)p->fel_buffers,(unsigned long long)p->fel_base,
      (unsigned long long)p->fel_el,(unsigned long long)p->fel_rpu,
      (unsigned long long)p->fel_shvc);
    stage(p,"fel-feed",detail);
  }
  if (p->fel_frame_reported || p->fel_buffers % 30 == 0) fel_probe_progress(p);
  if (p->fel_diagnostics && (p->shvc_enabled
#ifdef NV_WEBOS5_BX_FEL_TRIAL
                             || p->bx_base_trial
#endif
                            )) fel_trace_accepted(p, f, size);
}
#ifdef NV_WEBOS5_BX_FEL_TRIAL
static bool bx_base_key(const DtsFrame &f) {
  size_t prefix, at = nv_dv7_start(f.data, f.size, 0, &prefix);
  while (prefix && at + prefix + 2 <= f.size) {
    const size_t nal = at + prefix;
    const unsigned type = (f.data[nal] >> 1) & 63;
    if (type <= 31) return type >= 16 && type <= 23;
    at = nv_dv7_start(f.data, f.size, nal + 2, &prefix);
  }
  return false;
}
#endif
#endif
static void callback(int type, int64_t value, const char *str, void *ctx) {
  auto *p = static_cast<Pipeline *>(ctx);
  if (!p->alive) return;
  if (!p->callback_seen.exchange(true)) {
    char detail[48]; snprintf(detail,sizeof detail,"type=%d",type);
    stage(p,"native-callback",detail);
  }
  /* Seek is asynchronous. Old-segment frame clocks cannot acknowledge the
   * new position; wait for the native SEEKDONE before publishing them. */
  if (type == PF_EVENT_TYPE_FRAMEREADY && p->seeking) return;
#ifdef NV_EARC_TEST
  if (type == PF_EVENT_TYPE_FRAMEREADY) p->earc_first_frame = true;
#endif
#ifdef NV_DV_FEL
  constexpr int dropped_frame_event = 0x30; // PF_EVENT_TYPE_DROPPED_FRAME in the native API.
  if (type == dropped_frame_event && p->shvc_enabled) {
    // Firmware versions may give this numeric payload different meanings.
    if (p->fel_diagnostics) p->native_drop_value.store(value, std::memory_order_relaxed);
    p->native_drop_events.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  if (type == PF_EVENT_TYPE_FRAMEREADY && (p->shvc_enabled
#ifdef NV_WEBOS5_BX_FEL_TRIAL
      || p->bx_base_trial
#endif
      ) && !p->fel_frame_reported) {
    if (
#ifdef NV_WEBOS5_BX_FEL_TRIAL
        !p->bx_fel_trial &&
#endif
        p->shvc_enabled && !p->fel_probe.decoder_configured()) p->fel_frame_unconfigured = true;
    if (!p->fel_frame_reported.exchange(true))
      stage(p,"fel-state",p->fel_frame_unconfigured ?
            "Starfish FrameReady before SHVC configuration" : "Starfish FrameReady");
  }
#endif
  if (type == PF_EVENT_TYPE_STR_STATE_UPDATE__SEEKDONE && !p->seeking.exchange(false)) return;
  if (type != PF_EVENT_TYPE_STR_STATE_UPDATE__SEEKDONE && type != PF_EVENT_TYPE_STR_VIDEO_INFO && type != PF_EVENT_TYPE_FRAMEREADY && type != PF_EVENT_TYPE_INT_ERROR &&
      type != PF_EVENT_TYPE_STR_ERROR && type != PF_EVENT_TYPE_STR_STATE_UPDATE__LOADCOMPLETED &&
      type != PF_EVENT_TYPE_STR_STATE_UPDATE__PLAYING && type != PF_EVENT_TYPE_STR_STATE_UPDATE__PAUSED &&
      type != PF_EVENT_TYPE_STR_STATE_UPDATE__ENDOFSTREAM && type != 0x2c && type != 0x2d && type != 0x2e)
    return; /* Unused native metadata can exceed the main-thread queue's event budget. */
  /* The callback ABI shares one pointer slot across string and numeric
   * events. Numeric/frame/buffer notifications do not promise text there. */
  const bool textual = type == PF_EVENT_TYPE_STR_VIDEO_INFO || type == PF_EVENT_TYPE_STR_ERROR ||
    type == PF_EVENT_TYPE_STR_STATE_UPDATE__LOADCOMPLETED || type == PF_EVENT_TYPE_STR_STATE_UPDATE__PLAYING ||
    type == PF_EVENT_TYPE_STR_STATE_UPDATE__PAUSED || type == PF_EVENT_TYPE_STR_STATE_UPDATE__ENDOFSTREAM;
  if (!textual) str = nullptr;
  const char *video_json = type == PF_EVENT_TYPE_STR_VIDEO_INFO ? str : nullptr;
  if (str && strnlen(str,129) > 128) str = "native detail exceeds event budget";
  if (type == PF_EVENT_TYPE_STR_STATE_UPDATE__LOADCOMPLETED) p->completed = true;
#ifdef NV_HTTP_BUFFER_DIAG
  if(type==PF_EVENT_TYPE_INT_ERROR || type==PF_EVENT_TYPE_STR_ERROR) {
    char detail[64];snprintf(detail,sizeof detail,"type=%d code=%lld",type,(long long)value);
    stage(p,"native-error",detail);
  }
#endif
  if (p->event) {
    const char *name = nullptr;
    switch (type) {
      case PF_EVENT_TYPE_STR_STATE_UPDATE__SEEKDONE: name = "seekDone"; break;
      case PF_EVENT_TYPE_STR_STATE_UPDATE__LOADCOMPLETED: name = "loadCompleted"; break;
      case PF_EVENT_TYPE_STR_STATE_UPDATE__PLAYING: name = "playing"; break;
      case PF_EVENT_TYPE_STR_STATE_UPDATE__PAUSED: name = "paused"; break;
      case PF_EVENT_TYPE_STR_STATE_UPDATE__ENDOFSTREAM: name = "endOfStream"; break;
    }
    std::string j = event_prefix(p);
    if (video_json) {
      char hdr[48] = "";
      const double width = js_num(video_json,nullptr,"width",0);
      const double height = js_num(video_json,nullptr,"height",0);
      const double rate = js_num(video_json,nullptr,"frameRate",0);
      js_texto(video_json,nullptr,"hdrType",hdr,sizeof hdr);
      j += ",\"videoInfo\":{\"hdrType\":" + quote(hdr[0] ? hdr : "none");
      if (width > 0 && width <= 65536) j += ",\"width\":" + std::to_string(static_cast<int>(width));
      if (height > 0 && height <= 65536) j += ",\"height\":" + std::to_string(static_cast<int>(height));
      if (rate > 0 && rate <= 1000) j += ",\"frameRate\":" + std::to_string(rate);
      j += "}";
    }
    if (name) j += "," + quote(name) + ":{}";
    if (type == PF_EVENT_TYPE_FRAMEREADY)
      j += ",\"currentTime\":{\"currentTime\":" + std::to_string(value / 1000000) + "}";
    if (type == PF_EVENT_TYPE_INT_ERROR || type == PF_EVENT_TYPE_STR_ERROR)
      j += ",\"error\":{\"errorCode\":" + std::to_string(value) + ",\"errorText\":" + quote(str) + "}";
    j += ",\"dtsEvent\":{\"type\":" + std::to_string(type) + ",\"value\":" +
      std::to_string(value) + ",\"detail\":" + quote(str) + "}}";
    p->event(p->user,j.c_str());
  }
}
static int probe() { Native n; return n.open(); }
static void *create(const char *app, const char *window, void (*event)(void *,const char *), void *user) {
  std::unique_ptr<Pipeline> p(new (std::nothrow) Pipeline);
  if (!p || !p->n.open()) return nullptr;
  SF *storage = static_cast<SF *>(::operator new(sizeof(SF),std::nothrow));
  if (!storage) return nullptr;
  try { p->n.ctor(storage,nullptr); }
  catch (...) { ::operator delete(storage); return nullptr; }
  p->sf = storage;
  p->app = app ? app : ""; p->window = window ? window : "";
  refresh_media(p.get());
  p->event = event; p->user = user;
  stage(p.get(),"native-created",p->media.empty() ? "media ID pending" : "media ID available");
  return p.release();
}
static void destroy(void *ctx) { delete static_cast<Pipeline *>(ctx); }
static int64_t target_ns(double target) {
  return static_cast<int64_t>(target * 1000000000.0);
}
static bool valid_target(double t) { return std::isfinite(t) && t >= 0 && t < 9e9; }
static const char *video_codec(const char *c) {
  if (!strcmp(c,"h264")) return "H264";
  if (!strcmp(c,"hevc") || !strcmp(c,"h265")) return "H265";
  if (!strcmp(c,"vp9")) return "VP9";
  if (!strcmp(c,"av1")) return "AV1";
  return nullptr;
}
static int load(void *ctx,const DtsMediaInfo *m,double target) {
  auto *p = static_cast<Pipeline *>(ctx); const char *v = video_codec(m->video_codec);
  const bool ac3 = !strcmp(m->audio_codec,"ac3");
  const bool dv = m->dovi_profile != 0;
  bool valid_dv = (m->dovi_profile == 5 || m->dovi_profile == 8) &&
    !strcmp(v ? v : "", "H265") && m->dovi_bl_present && m->dovi_rpu_present && !m->dovi_el_present;
#ifdef NV_DV_FEL
  if (p->shvc_enabled) {
    valid_dv = v && !strcmp(v, "H265") && m->dovi_profile == 8 &&
      m->dovi_bl_compatibility_id == 1 && m->dovi_bl_present &&
      m->dovi_el_present && m->dovi_rpu_present;
    if (!valid_dv) {
      p->error = "SHVC/FEL requires HEVC with P8.1 RPU and both picture layers";
      return 0;
    }
  }
#endif
  /* AC-3 (DTS converted to 5.1, or passed through on the Dolby Vision path)
   * and E-AC-3 (passed through). Names and the ac3PlusInfo block are the ones
   * libpf-1.0.so parses on webOS 4.10; on the LG C9 E-AC-3 5.1 was heard and
   * a passed-through AC-3 5.1 track played with codec "AC3" + ac3PlusInfo. */
  /* DTS (untouched) only from the Dolby Vision path with DTS off on a TV that
   * declares DTS (tv.model.edidType). Experimental: nobody had sent "DTS"
   * here before; a refusal ends the session and the TV player takes over. */
  const bool dts = !strcmp(m->audio_codec,"dts");
  const char *pass = !strcmp(m->audio_codec,"eac3") ? "AC3 PLUS" : ac3 ? "AC3" : dts ? "DTS" : nullptr;
  const bool audio_ok = pass ? (m->channels > 0 && m->channels <= 8 && m->sample_rate > 0)
    : (!strcmp(m->audio_codec,"aac") && m->channels == 2 && m->sample_rate == 48000);
#ifdef NV_EARC_TEST
  const bool earc = bool(p->earc);
#else
  const bool earc = false;
#endif
  const bool video_only = dts_media_video_only(m);
  const bool needs_audio = !earc && !video_only;
  if (p->loaded || !v || !valid_target(target) || m->width <= 0 || m->height <= 0 || (needs_audio && !audio_ok) ||
      (dv && !valid_dv) || (m->hdr[0] && strcmp(m->hdr,"SDR") && strcmp(m->hdr,"PQ") &&
      strcmp(m->hdr,"HDR10") && strcmp(m->hdr,"HLG") && !(dv && !strcmp(m->hdr,"DolbyVision")))) {
    p->error = "unsupported codec, HDR/Dolby Vision metadata, target or repeated load"; return 0;
  }
#ifdef NV_HEVC_SEI_TEST
  p->hevc_sei=!strcmp(m->video_codec,"hevc") || !strcmp(m->video_codec,"h265");
#ifdef NV_DV_FEL
  if (p->shvc_enabled) p->hevc_sei = false;  /* Preserve the converter access units. */
#endif
#endif
  std::ostringstream j;
  j << "{\"args\":[{\"mediaTransportType\":\"BUFFERSTREAM\",\"option\":{\"appId\":" << quote(p->app.c_str());
  if (!p->window.empty()) j << ",\"windowId\":" << quote(p->window.c_str());
  if (!needs_audio) j << ",\"needAudio\":false";
  j << ",\"queryPosition\":false,\"externalStreamingInfo\":{\"contents\":{\"codec\":{\"video\":" << quote(v);
  if (needs_audio) j << ",\"audio\":" << quote(pass ? pass : "AAC");
  j << "}";
  if (dv) j << ",\"DolbyHdrInfo\":{\"encryptionType\":\"clear\",\"profileId\":"
    << m->dovi_profile << ",\"trackType\":\"single\"}";
  j << ",\"format\":\"RAW\",\"provider\":\"Chrome\",\"esInfo\":{\"pauseAtDecodeTime\":true,\"seperatedPTS\":true,\"ptsToDecode\":"
    << target_ns(target) << ",\"videoWidth\":" << m->width << ",\"videoHeight\":" << m->height;
  if (m->fps_num > 0 && m->fps_den > 0) j << ",\"videoFpsValue\":" << m->fps_num << ",\"videoFpsScale\":" << m->fps_den;
  j << "}";
  if (needs_audio && dts) j << ",\"dtsInfo\":{\"channels\":" << m->channels << ",\"frequency\":"
    << m->sample_rate / 1000.0 << "}";
  else if (needs_audio && pass) j << ",\"ac3PlusInfo\":{\"channels\":" << m->channels << ",\"frequency\":"
    << m->sample_rate / 1000.0 << "}";
  else if (needs_audio) j << ",\"aacInfo\":{\"channels\":" << m->channels << ",\"frequency\":"
    << m->sample_rate / 1000.0 << ",\"profile\":2,\"format\":\"raw\"}";
  j << "},\"bufferingCtrInfo\":{\"srcBufferLevelVideo\":{\"minimum\":0,\"maximum\":8388608},\"srcBufferLevelAudio\":{\"minimum\":0,\"maximum\":2097152}}},\"transmission\":{\"contentsType\":\"LIVE\",\"trickType\":\"client-side\"}}}]}";
  /* Foreground notification is advisory: both reference players still Load
   * when it returns false. The visible application's state is already managed
   * by webOS; let Load report whether resources can actually be acquired. */
  { char d[96]; snprintf(d,sizeof d,"dv=%d profile=%d audio=%s ch=%d",int(dv),m->dovi_profile,
      earc ? "eARC (video-only Starfish)" : video_only ? "none" : (pass ? pass : "AAC"),m->channels); stage(p,"native-load-requested",d); }
#ifdef NV_DTS_PICTURE_DIAG
  p->picture_codec=m->video_codec;
#endif
#ifdef NV_HTTP_BUFFER_DIAG
  { char detail[160];snprintf(detail,sizeof detail,
      "size=%dx%d fps=%d/%d colour=%d/%d/%d dv=%d compat=%d rpu=%d el=%d bl=%d",
      m->width,m->height,m->fps_num,m->fps_den,m->color_primaries,m->color_transfer,m->color_matrix,
      m->dovi_profile,m->dovi_bl_compatibility_id,m->dovi_rpu_present,m->dovi_el_present,m->dovi_bl_present);
    stage(p,"native-video-config",detail);
  }
#endif
#ifdef NV_DV_FEL
#ifdef NV_WEBOS5_BX_FEL_TRIAL
  p->bx_fel_trial = p->bx_base_trial ||
                   (p->shvc_enabled && p->fel_diagnostics && fel_bx_trial::on_target());
  if (p->bx_fel_trial) {
    p->fel_probe.enable_bx_trial();
    stage(p, "fel-bx-ab", p->bx_base_trial ? "BASE: single-layer P8.1 on BX OMX"
                                          : "FEL: two-layer SHVC with P8.1 RPU on BX OMX");
  }
#endif
  if (p->shvc_enabled) {
    char detail[128];
    const char *subprofile = m->dovi_profile == 8 && m->dovi_bl_compatibility_id == 1 ? ".1" : "";
    snprintf(detail, sizeof detail, "BUFFERSTREAM SHVC/FEL C P%d%s/single | BL=%d EL=%d RPU=%d",
      m->dovi_profile,subprofile,
      m->dovi_bl_present,m->dovi_el_present,m->dovi_rpu_present);
    stage(p,"fel-load",detail);
  }
  if ((p->shvc_enabled
#ifdef NV_WEBOS5_BX_FEL_TRIAL
       || p->bx_base_trial
#endif
      ) && p->fel_diagnostics) {
    p->fel_pixel_session = next_fel_trace_id();
    p->fel_trace_id = next_fel_trace_id();
    std::printf("[fel-trace] id=%u begin kind=load mode=%s target_ns=%lld limit=%u\n",
                p->fel_trace_id, p->fel_output_mode(),
                (long long)target_ns(target), fel_trace_limit);
    std::fflush(stdout);
  }
  if (p->fel_diagnostics) {
    std::printf("[fel-pts] session=%u mode=%s begin target_ns=%lld window_ms=%u buffer_limit=%u\n",
                p->fel_pixel_session, p->fel_output_mode(), (long long)target_ns(target),
                unsigned(FelPtsWindow::window_ms), unsigned(FelPtsWindow::max_frames));
    std::fflush(stdout);
  }
  if (p->shvc_enabled
#ifdef NV_WEBOS5_BX_FEL_TRIAL
      || p->bx_base_trial
#endif
      ) {
    p->fel_probe.start(p->fel_trace_id, p->fel_diagnostics);
    const char *detail = p->fel_probe.watching();
    if (!detail) {
      p->error = std::string("SHVC/FEL C before Load: ") + p->fel_probe.error();
      return 0;
    }
    p->fel_probe_active = true;
    stage(p, "fel-probe", detail);
  }
#endif
  if (!p->n.foreground(p->sf)) stage(p,"native-foreground-refused","continuing to Load");
  if (!p->n.load(p->sf,j.str().c_str(),callback,p)) {
#ifdef NV_DV_FEL
    if (p->shvc_enabled) stage(p,"fel-state","Starfish Load refused");
    fel_probe_progress(p, true);
#endif
    p->error = "Starfish Load refused"; return 0;
  }
  p->error.clear(); p->loaded = true; p->needs_audio = needs_audio;
#ifdef NV_DV_FEL
  if (p->shvc_enabled && !p->fel_frame_reported) stage(p,"fel-state","Starfish Load accepted");
#ifdef NV_WEBOS5_FEL_GRAPH
  if (p->shvc_enabled
#ifdef NV_WEBOS5_BX_FEL_TRIAL
      || p->bx_base_trial
#endif
      ) p->fel_probe.log_graph("after-load");
#endif
  fel_probe_progress(p);
  if (p->poisoned || !fel_whole_au_ok(p)) return 0;
  fel_output_progress(p);
#endif
  refresh_media(p);
  stage(p,"native-load-accepted");
  return 1;
}
static int play(void *ctx) {
  auto *p = static_cast<Pipeline *>(ctx); p->want_play = true;
  if (!p->loaded || p->poisoned) return 0;
  if (!p->completed || p->seeking) return 1; /* Intent is applied on worker feed/eos after preroll. */
  /* Some firmware completes Load synchronously before accepting any packets.
   * Both configured streams need their first packet before initial Play.
   * Once started, pause/resume controls keep their normal immediate ordering. */
  if (!p->started && ((p->needs_audio && !p->audio_fed) || !p->video_fed)) return 1;
  if (p->play_issued) return 1;
#ifdef NV_DV_FEL
  if (p->shvc_enabled && !p->started && !p->shvc_display_aus && !p->shvc_preroll_full) {
    if (!p->shvc_wait_logged) {
      stage(p,"fel-state","SHVC preroll: waiting for first display AU before Play");
      p->shvc_wait_logged = true;
    }
    return 1;
  }
  if (p->shvc_enabled && !p->shvc_play_logged) {
    p->shvc_play_logged = true;
    stage(p,"fel-state",p->shvc_display_aus ?
          "SHVC Play: first display AU queued" : "SHVC Play: draining full reference preroll");
    if (
#ifdef NV_WEBOS5_BX_FEL_TRIAL
        !p->bx_fel_trial &&
#endif
        p->fel_probe_active && !p->fel_probe.decoder_values_match("before-Play"))
      stage(p,"fel-probe","SHVC: decoder configuration pending at Play");
  }
#endif
#ifdef NV_DV_FEL
  if (p->fel_diagnostics && !p->started) {
    // The downstream chain can finish linking between Load and initial Play.
    p->fel_output_next = {};
    fel_output_progress(p);
  }
#endif
  if (!p->n.play(p->sf)) {
#ifdef NV_DV_FEL
    fel_probe_progress(p, true);
#endif
    p->error = "Starfish Play refused";
    return 0;
  }
  p->play_issued = true; p->pause_issued = false; p->started = true;
  char detail[48];snprintf(detail,sizeof detail,"count=%u",++p->play_count);
  stage(p,"native-play-accepted",detail);
  return 1;
}
static int feed(void *ctx,const DtsFrame *f) {
  auto *p = static_cast<Pipeline *>(ctx);
  if (!p->loaded || p->poisoned || !f->data || !f->size || f->size > 16u*1024u*1024u ||
      (f->kind != DTS_VIDEO && f->kind != DTS_AUDIO) || f->pts_ns < 0) {
    p->error = "invalid packet or unavailable pipeline"; return -1;
  }
#ifdef NV_EARC_TEST
  if (p->earc && f->kind == DTS_AUDIO) {
    if (!p->earc->enqueue(*f)) {
      p->error = "eARC startup queue exhausted";
      return -1;
    }
    return 1;
  }
#endif
#ifdef NV_DV_FEL
  if (!p->video_fed || p->fel_frame_reported) fel_probe_progress(p);
  if (p->poisoned || !fel_whole_au_ok(p)) return -1;
  fel_output_progress(p);
#endif
#ifdef NV_DV_FEL
  auto *bridge = p->fel_probe.au_bridge();
  const bool whole_video = bridge && f->kind == DTS_VIDEO;
  if (whole_video && !p->shvc_relay_armed) {
    if (const char *why = p->fel_probe.arm_parser()) {
      if (!fel_whole_au_ok(p)) return -1;
      const auto now = std::chrono::steady_clock::now();
      if (p->shvc_relay_deadline.time_since_epoch().count() == 0) {
        p->shvc_relay_deadline = now + std::chrono::milliseconds(1500);
        stage(p, "fel-state", "SHVC/FEL C waiting for linked parser and DV bin");
#ifdef NV_WEBOS5_FEL_GRAPH
        p->fel_probe.log_graph("first-wait");
#endif
      }
      if (now < p->shvc_relay_deadline) return 0;
#ifdef NV_WEBOS5_FEL_GRAPH
      p->fel_probe.log_graph("relay-timeout");
#endif
      p->error = std::string("SHVC/FEL C unavailable: ") + why;
      p->poisoned = true;
      stage(p, "fel-state", p->error.c_str());
      return -1;
    }
    p->shvc_relay_armed = true;
    stage(p, "fel-state", "SHVC/FEL C parser relay armed before video Feed");
#ifdef NV_WEBOS5_FEL_GRAPH
    p->fel_probe.log_graph("relay-armed");
#endif
  }
#endif
  try {
#ifdef NV_DV_FEL
    if (whole_video) {
      // BUFFERSTREAM can reject the same AU many times. Keep its immutable
      // storage across BufferFull and verify it if a caller supplies a new AU.
      auto &saved = p->whole_pending;
      if (saved && saved->size() == f->size && !std::memcmp(saved->data(), f->data, f->size)) {
        if (p->fel_diagnostics) p->whole_reused_bytes += f->size;
      } else {
        if (saved) p->fel_trace_ready = false;
        saved = std::make_shared<FelAuBridge::Payload>(f->data, f->data + f->size);
        if (p->fel_diagnostics) p->whole_copied_bytes += f->size;
      }
    } else
#endif
    {
      p->pending.assign(f->data, f->data + f->size);
    }
  } catch (const std::bad_alloc &) {
    p->error = "packet copy allocation failed";
    return -1;
  }
#ifdef NV_DV_FEL
  const auto &packet = whole_video ? *p->whole_pending : p->pending;
#else
  const auto &packet = p->pending;
#endif
#ifdef NV_DTS_PICTURE_DIAG
  const bool inspect=f->kind==DTS_VIDEO && nv_video_picture_sample(p->picture_count+1) &&
    p->picture_logged!=p->picture_count+1;
  const int copy_ok=inspect ? !memcmp(f->data,packet.data(),f->size) : -1;
#endif
#ifdef NV_HEVC_SEI_TEST
  if(f->kind==DTS_VIDEO && p->hevc_sei
#ifdef NV_DV_FEL
     && !whole_video
#endif
  ) {
    NvHevcSeiReport report;size_t retained=p->pending.size();
    int changed=nv_hevc_sei_filter(p->pending.data(),p->pending.size(),&retained,&report);
    if(changed<0){p->poisoned=true;p->error="HEVC metadata filter validation failed";return -1;}
    bool invalid=report.malformed || report.oversized;
    if(!p->sei_logged || (changed && !p->sei_removed) || (invalid && !p->sei_invalid)) {
      char detail[160];snprintf(detail,sizeof detail,
        "found=%u removed=%u malformed=%u oversize=%u before=%zu after=%zu prefix=%u suffix=%u",
        report.removed,changed?report.removed:0,report.malformed,report.oversized,
        f->size,retained,report.prefix,report.suffix);
      stage(p,"hevc-sei",detail);p->sei_logged=true;
    }
    p->sei_removed|=changed!=0;p->sei_invalid|=invalid;
    p->pending.resize(retained);
    if(p->pending.empty()) {
      if(!p->sei_dropped){stage(p,"hevc-sei-drop","metadata-only packet; waiting for picture");p->sei_dropped=true;}
#ifdef NV_DTS_PICTURE_DIAG
      if(f->kind==DTS_VIDEO && p->picture_count<120)p->picture_count++;
#endif
      // Removing standalone dynamic metadata must not pretend a picture was
      // fed or start the decoder before its first genuine audio/video packets.
      return 1;
    }
  }
#endif
  char j[256];
  snprintf(j,sizeof j,"{\"bufferAddr\":\"%p\",\"bufferSize\":%zu,\"pts\":%lld,\"esData\":%d}",
    static_cast<const void *>(packet.data()), packet.size(), static_cast<long long>(f->pts_ns), f->kind);
#ifdef NV_DV_FEL
  if (p->fel_diagnostics && (p->shvc_enabled
#ifdef NV_WEBOS5_BX_FEL_TRIAL
                             || p->bx_base_trial
#endif
                            ) && f->kind == DTS_VIDEO &&
      p->fel_trace_feed.buffers < fel_trace_limit && !p->fel_trace_ready) {
    /* The worker retries the same AU on BufferFull. Fingerprint it once,
     * before Feed, and add it to the accepted sequence only on Ok. */
    p->fel_trace_pending = fel_trace_inspect(packet.data(), packet.size(), 0, p->fel_trace_feed.total);
    p->fel_trace_ready = true;
    if (p->fel_trace_needs_anchor) {
      const auto &packet = p->fel_trace_pending;
      const auto &layer0 = packet.packet.layer[0];
      p->fel_trace_ready = packet.valid && layer0.nals;
      if (p->fel_trace_ready) {
        p->fel_probe.set_sink_anchor(layer0);
        std::printf("[fel-trace] id=%u side=feed anchor=armed pts_ns=%lld v0=%u/%016llx\n",
                    p->fel_trace_id, (long long)f->pts_ns, layer0.nals, (unsigned long long)layer0.hash);
        std::fflush(stdout);
        p->fel_trace_needs_anchor = false;
      }
    }
  }
  uint64_t whole_id = 0;
  if (whole_video) {
    whole_id = bridge->enqueue(p->whole_pending, f->pts_ns,
        f->duration_ns > 0 ? uint64_t(f->duration_ns) : UINT64_MAX,
#ifdef NV_WEBOS5_BX_FEL_TRIAL
        p->bx_base_trial ? bx_base_key(*f) :
#endif
        f->flags & DTS_FRAME_SHVC_KEY);
    if (!whole_id) {
      if (!fel_whole_au_ok(p)) return -1;
      p->shvc_preroll_full = true;
      if (!p->shvc_relay_full_logged) {
        stage(p, "fel-state", "SHVC/FEL C relay queue full; waiting for decoder");
        p->shvc_relay_full_logged = true;
      }
      if (p->want_play && p->completed && !p->play_issued && !play(p)) return -1;
      return 0;
    }
  }
#endif
  const std::string result = p->n.feed(p->sf,j);
#ifdef NV_DTS_PICTURE_DIAG
  const bool accepted=result.find("Pending")==std::string::npos && result.find("Ok")!=std::string::npos;
  if(inspect) {
    DtsFrame copy=*f;copy.data=packet.data();copy.size=packet.size();
    nv_video_picture_log("native-copy",p->picture_epoch,p->picture_count+1,&copy,p->picture_codec.c_str(),accepted?1:0,copy_ok);
    p->picture_logged=p->picture_count+1;
  }
  if(f->kind==DTS_VIDEO && accepted && p->picture_count<120)p->picture_count++;
#endif
  if (result.find("Pending") == std::string::npos && result.find("BufferFull") != std::string::npos) {
    p->pending.clear();
#ifdef NV_DV_FEL
    if (whole_id) bridge->cancel(whole_id);
    if (!fel_whole_au_ok(p)) return -1;
    if (p->shvc_enabled && f->kind == DTS_VIDEO && !p->shvc_display_aus)
      p->shvc_preroll_full = true;
#endif
    ++p->refused_feeds;
    /* Keep diagnostics bounded: ordinary alternating Full/Ok replies must
     * not flood the application's event queue. Sustained refusal identifies
     * the stream holding up demux progress without exposing packet pointers. */
    if (!p->backpressure_reported || p->refused_feeds % 500 == 0) {
      p->backpressure_reported = true;
      char detail[160];
      snprintf(detail,sizeof detail,"kind=%s ptsNs=%lld bytes=%zu retries=%llu ready=%d play=%d",
        f->kind == DTS_AUDIO ? "audio" : "video",static_cast<long long>(f->pts_ns),
        f->size,static_cast<unsigned long long>(p->refused_feeds),
        int(p->completed.load()),int(p->play_issued));
      stage(p,"native-buffer-full",detail);
    }
    /* Completion can arrive while the preroll buffers are already full.
     * Applying a deferred Play must not depend on accepting another packet:
     * the stopped decoder may need that one control to drain its queue. */
    if (p->want_play && p->completed && !p->play_issued && !play(p)) return -1;
    return 0;
  }
  if (result.find("Pending") == std::string::npos && result.find("Ok") != std::string::npos) {
#ifdef NV_DV_FEL
    if ((p->shvc_enabled
#ifdef NV_WEBOS5_BX_FEL_TRIAL
         || p->bx_base_trial
#endif
        ) && f->kind == DTS_VIDEO) fel_feed_accepted(p, f, packet);
    if (!fel_whole_au_ok(p)) return -1;
    if (whole_video) p->whole_pending.reset();
#endif
    p->pending.clear();
    if (p->poisoned) return -1;
    if (p->refused_feeds >= 500) {
      char detail[64];
      snprintf(detail,sizeof detail,"retries=%llu",static_cast<unsigned long long>(p->refused_feeds));
      stage(p,"native-buffer-drained",detail);
    }
    p->refused_feeds = 0;
    refresh_media(p);
    bool &first = f->kind == DTS_AUDIO ? p->audio_fed : p->video_fed;
    if (!first) { first = true; stage(p,f->kind == DTS_AUDIO ? "audio-feed-accepted" : "video-feed-accepted"); }
    if (p->want_play && p->completed && !p->play_issued && !play(p)) return -1;
    return 1;
  }
#ifdef NV_DV_FEL
  if (p->shvc_enabled)
    stage(p,"fel-state",result.find("Pending") == std::string::npos ?
          "Starfish Feed rejected" : "Starfish Feed Pending");
  fel_probe_progress(p, true);
#endif
  /* No published Pending completion/ownership contract: retain until native teardown. */
  p->poisoned = true; p->error = "unrecognized/asynchronous Feed result: " + result;
  return -1;
}
static int pause(void *ctx) {
  auto *p = static_cast<Pipeline *>(ctx); p->want_play = false;
  if (!p->loaded || p->poisoned) return 0;
  if (!p->completed || p->seeking) return 1;
  if (p->pause_issued) return 1;
#ifdef NV_EARC_TEST
  if (p->earc) p->earc->pause();
#endif
  if (!p->n.pause(p->sf)) { p->error = "Starfish Pause refused"; return 0; }
  p->play_issued = false; p->pause_issued = true;
  char detail[48];snprintf(detail,sizeof detail,"count=%u",++p->pause_count);
  stage(p,"native-pause-accepted",detail);
  return 1;
}
static int flush(void *ctx,double target) {
  auto *p = static_cast<Pipeline *>(ctx);
  if (!p->loaded || p->poisoned || !valid_target(target)) return 0;
#ifdef NV_EARC_TEST
  if (p->earc) return 0; // A seek needs a fresh carrier and Starfish clock.
#endif
#ifdef NV_DV_FEL
  if (p->shvc_enabled) {
    p->error = "SHVC/FEL seek requires a new native decoder";
    stage(p,"fel-state","SHVC seek: reloading decoder for fresh SHVC preroll");
    return 0;
  }
#endif
  /* The ABI table retains its historic name "flush". A raw flush with
   * ptsToDecode does not reset the BUFFERSTREAM segment on the C5. Use the
   * public native Seek protocol instead: decimal MILLISECONDS, not JSON/ns.
   * See the pinned webOS Chromium reference in tools/dts-pipeline/README.md.
   * No access to SDK private padding/player/pipeline layouts is required. */
  if (!p->n.seek) {
    p->error = "Starfish Seek unavailable";
    stage(p,"native-seek-unavailable"); return 0;
  }
  const auto ms = static_cast<int64_t>(target * 1000.0);
  const std::string payload = std::to_string(ms);
  p->seeking = true; // Set before the call: SEEKDONE may be synchronous.
  if (!p->n.seek(p->sf,payload.c_str())) {
    p->seeking = false; p->error = "Starfish Seek refused";
    stage(p,"native-seek-refused"); return 0;
  }
  p->error.clear();
  p->play_issued = p->pause_issued = p->started = false;
  p->audio_fed = p->video_fed = false;
  p->refused_feeds = 0;
#ifdef NV_DTS_PICTURE_DIAG
  p->picture_epoch++;p->picture_count=p->picture_logged=0;
#endif
#ifdef NV_HEVC_SEI_TEST
  p->sei_logged=p->sei_removed=p->sei_invalid=p->sei_dropped=false;
#endif
  stage(p,"native-seek-accepted",payload.c_str());
  return 1;
}
static int eos(void *ctx) {
  auto *p = static_cast<Pipeline *>(ctx);
  if (!p->loaded || p->poisoned) return 0;
#ifdef NV_DV_FEL
  /* The decoder can expose its first frame on drain for a short clip. */
  fel_probe_progress(p, !p->shvc_enabled);
  if (p->poisoned || !fel_whole_au_ok(p)) return 0;
#endif
  if (p->want_play && p->completed && !p->play_issued && !play(p)) return 0;
#ifdef NV_EARC_TEST
  if (p->earc) p->earc->eos();
#endif
  if (!p->n.eos(p->sf)) { p->error = "Starfish pushEOS refused"; return 0; }
  return 1;
}
static const char *media_id(void *ctx) {
  auto *p = static_cast<Pipeline *>(ctx);
  refresh_media(p);
  return p->media.c_str();
}
static const char *error(void *ctx) { return static_cast<Pipeline *>(ctx)->error.c_str(); }
static int volume(void *ctx,int pct) {
  auto *p = static_cast<Pipeline *>(ctx);
  if (!p->n.volume || !p->loaded || p->poisoned) return 0;
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  std::string j = "{\"mediaId\":" + quote(p->media.c_str()) + ",\"volume\":" +
    std::to_string(pct) + ",\"ease\":{\"duration\":0,\"type\":\"Linear\"}}";
  if (!p->n.volume(p->sf,j.c_str())) { p->error = "Starfish volume refused"; return 0; }
  return 1;
}
extern "C" const DtsAdapter *nuvio_dts_adapter_v2() {
  static const DtsAdapter api = {DTS_ADAPTER_ABI,sizeof(DtsAdapter),probe,create,destroy,load,feed,play,pause,flush,eos,media_id,error,volume};
  return &api;
}
#ifdef NV_DV_FEL
extern "C" int nuvio_dts_adapter_trace_scene(void *ctx, double position) {
  auto *p = static_cast<Pipeline *>(ctx);
  if (!p || !p->fel_diagnostics || !p->shvc_enabled || !p->loaded || p->poisoned || !valid_target(position)) return 0;
  const unsigned id = next_fel_trace_id();
  if (!p->fel_probe_checked || !p->fel_probe.rearm_sink(id)) {
    stage(p,"fel-trace","Scene trace: decoder not ready");
    return 0;
  }

  auto &feed = p->fel_trace_feed;
  if (feed.buffers && feed.buffers < fel_trace_limit) feed.summary("feed", p->fel_trace_id);
  p->fel_trace_id = id;
  p->fel_trace_start_au = p->fel_buffers;
  feed = FelTraceWindow{};
  p->fel_trace_ready = p->fel_trace_done = false;
  p->fel_trace_needs_anchor = true;
  std::printf("[fel-trace] id=%u begin kind=scene marked_ns=%lld limit=%u\n",
              id, (long long)target_ns(position), fel_trace_limit);
  std::fflush(stdout);
  char detail[112];
  std::snprintf(detail,sizeof detail,"Trace #%u | scene %.3fs | waiting for next Feed AU",id,position);
  stage(p,"fel-trace",detail);
  return 1;
}

extern "C" void nuvio_dts_adapter_enable_fel_diagnostics(void *ctx) {
  auto *p = static_cast<Pipeline *>(ctx);
  if (p && !p->loaded) p->fel_diagnostics = true;
}

#ifdef NV_WEBOS5_BX_FEL_TRIAL
extern "C" void nuvio_dts_adapter_enable_bx_base_trial(void *ctx) {
  auto *p = static_cast<Pipeline *>(ctx);
  if (p && !p->loaded && fel_bx_trial::on_target()) {
    p->bx_base_trial = true;
    p->fel_diagnostics = true;
  }
}
#endif
extern "C" int nuvio_dts_adapter_enable_shvc(void *ctx) {
  auto *p = static_cast<Pipeline *>(ctx);
  if (!p || p->loaded) return 0;
  p->shvc_enabled = true;
  return 1;
}
#endif


#ifdef NV_EARC_TEST
extern "C" int nuvio_dts_adapter_earc_probe() { return EarcAudio::supported(); }
extern "C" int nuvio_dts_adapter_earc_setup(void *ctx, int codec, int atmos, int sample_rate) {
  auto *p = static_cast<Pipeline *>(ctx);
  if (!p || p->loaded || sample_rate <= 0 ||
      (codec != DTS_EARC_TRUEHD && codec != DTS_EARC_DTSHD_MA)) return 0;
  p->earc.reset(new (std::nothrow) EarcAudio);
  return p->earc && p->earc->open(codec, atmos != 0, sample_rate);
}
extern "C" int nuvio_dts_adapter_earc_step(void *ctx) {
  auto *p = static_cast<Pipeline *>(ctx);
  if (!p || !p->earc) return 0;
  refresh_media(p);
  try {
    if (p->earc->tick(p->media.c_str(), p->play_issued, p->earc_first_frame)) return 1;
  } catch (const std::bad_alloc &) { /* Fall back to the ordinary audio path. */ }
  p->error = "eARC route failed to acquire or keep bitstream output";
  stage(p, "earc-fallback", p->error.c_str());
  return 0;
}
#endif
