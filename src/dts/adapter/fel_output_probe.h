#ifndef NV_FEL_OUTPUT_PROBE_H
#define NV_FEL_OUTPUT_PROBE_H

#include "fel_gst_abi.h"
#include "fel_pixel_sample.h"
#include "fel_pts_trace.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <memory>
#include <mutex>
#include <new>
#include <vector>

struct FelOutputSample {
  uint64_t buffers = 0, gaps = 0, pts = UINT64_MAX;
  unsigned pads = 0;
  char caps[80] = "", memory[16] = "";
  int y_min = -1, y_max = -1;
  const char *pixel_status = "waiting";
  size_t pixel_bytes = 0;
  bool video_meta = false;
  unsigned pixel_count = 0;
  std::array<FelPixelSample, 8> pixels;
};

struct FelOutputStats {
  const char *status = "GStreamer output probe unavailable";
  FelOutputSample decoder, renderer;
  uint64_t rendered = 0, dropped = 0;
  bool sink_stats = false;
};

/* Read-only: follow the decoder's actual GStreamer links. Tunnelled firmware
 * may expose no source data or video sink; that is reported as unavailable. */
class FelOutputProbe : public std::enable_shared_from_this<FelOutputProbe> {
  using Callback = int (*)(void *, void *, void *);
  struct Api {
    void *(*ref)(void *);
    void (*unref)(void *);
    unsigned long (*add)(void *, unsigned, Callback, void *, void (*)(void *));
    void (*remove)(void *, unsigned long);
    int (*foreach_src)(void *, Callback, void *);
    void *(*peer)(void *);
    void *(*parent_element)(void *);
    void *(*ghost_target)(void *);
    void *(*proxy_internal)(void *);
    size_t (*ghost_type)(), (*proxy_type)(), (*base_sink_type)();
    int (*is_a)(void *, size_t);
    const char *(*type_name)(void *);
    const char *(*metadata)(void *, const char *);
    const char *(*str)(const void *, const char *);
    const char *(*structure_name)(const void *);
    int (*get_int)(const void *, const char *, int *);
    int (*get_u64)(const void *, const char *, uint64_t *);
    const void *(*event_structure)(void *);
    void (*parse_caps)(void *, void **);
    const void *(*caps_structure)(void *, unsigned);
    unsigned (*caps_size)(void *);
    void *(*current_caps)(void *);
    void (*mini_unref)(void *);
    const void *(*caps_features)(void *, unsigned);
    int (*feature)(const void *, const char *);
    unsigned (*list_length)(void *);
    void *(*list_buffer)(void *, unsigned);
    void (*weak_ref)(void *, void (*)(void *, void *), void *);
    unsigned (*memory_count)(void *);
    size_t (*buffer_size)(void *);
    unsigned (*buffer_flags)(void *);
    int (*map_buffer)(void *, fel_gst::MapInfo *, int);
    void (*unmap_buffer)(void *, fel_gst::MapInfo *);
    void *(*peek_memory)(void *, unsigned);
    int (*memory_is)(void *, const char *);
    void *(*sink_stats)(void *);
    void (*free_structure)(void *);
    void *(*video_meta)(void *);
    int (*map_plane)(void *, unsigned, fel_gst::MapInfo *, void **, int *, int);
    int (*unmap_plane)(void *, unsigned, fel_gst::MapInfo *);
  };
  struct Tap {
    Api api;
    FelOutputSample sample;
    std::mutex lock;
    FelPixelFormat format = FelPixelFormat::Unknown;
    uint64_t last_pixel_pts = UINT64_MAX;
    int width = 0, height = 0;
    std::shared_ptr<std::atomic<bool>> list_live;
    std::vector<void *> list_members;
    unsigned list_next = 0, list_count = 0;
    std::weak_ptr<FelOutputProbe> decoder_owner;
    std::atomic<unsigned> early_discovery_attempts{0};
    FelPtsWindow timestamps;
    FelPtsWindow::Clock::time_point origin;
    Tap(Api a, FelPtsWindow::Clock::time_point start) : api(a), origin(start) {}
  };
  struct Watch {
    void *pad = nullptr, *sink = nullptr;
    unsigned long hook = 0;
    std::shared_ptr<Tap> tap;
  };
  struct SinkStats {
    FelOutputStats &out;
    std::array<void *, 12> counted{};
    unsigned count = 0;
    explicit SinkStats(FelOutputStats &value) : out(value) {}
  };
  struct Route {
    FelOutputProbe *probe;
    SinkStats *stats;
    std::array<void *, 64> visited{};
    unsigned count = 0;
    explicit Route(FelOutputProbe *value, SinkStats *samples = nullptr) : probe(value), stats(samples) {}
    ~Route() { for (unsigned i = 0; i < count; ++i) probe->api.unref(visited[i]); }
  };
  struct NextPads {
    Route &route;
    unsigned count;
  };

  Api api{};
  const bool detailed;
  std::mutex lock;
  void *decoder = nullptr;
  std::array<Watch, 12> watches;
  std::atomic<bool> renderer_attached{false};
  const FelPtsWindow::Clock::time_point origin = FelPtsWindow::Clock::now();

  template<class T>
  static bool load(void *lib, T &fn, const char *name) {
    fn = reinterpret_cast<T>(dlsym(lib, name));
    return fn != nullptr;
  }

  static void inspect_caps(Tap &tap, void *caps) {
    const auto &a = tap.api;
    if (!caps || a.caps_size(caps) != 1) return;
    const auto *s = a.caps_structure(caps, 0);
    const auto *features = a.caps_features(caps, 0);
    if (!s || !features) return;
    const char *type = a.structure_name(s);
    const char *format = a.str(s, "format");
    const char *color = a.str(s, "colorimetry");
    tap.width = tap.height = 0;
    a.get_int(s, "width", &tap.width);
    a.get_int(s, "height", &tap.height);
    tap.format = FelPixelFormat::Unknown;
    if (type && !std::strcmp(type, "video/x-raw") && a.feature(features, "memory:SystemMemory") && format) {
      if (!std::strcmp(format, "I420")) tap.format = FelPixelFormat::I420;
      else if (!std::strcmp(format, "NV12")) tap.format = FelPixelFormat::NV12;
      else if (!std::strcmp(format, "P010_10LE")) tap.format = FelPixelFormat::P010;
    }
    tap.sample.y_min = tap.sample.y_max = -1;
    std::snprintf(tap.sample.caps, sizeof tap.sample.caps, "%.24s/%.10s %dx%d %.18s",
                  type ? type : "?", format ? format : "-", tap.width, tap.height, color ? color : "-");
  }

  static void inspect_event(Tap &tap, void *event) {
    const auto &a = tap.api;
    const auto *event_info = a.event_structure(event);
    const char *name = event_info ? a.structure_name(event_info) : nullptr;
    if (!name) return;
    if (!std::strcmp(name, "GstEventGap")) ++tap.sample.gaps;
    if (std::strcmp(name, "GstEventCaps")) return;
    void *caps = nullptr;
    a.parse_caps(event, &caps);
    inspect_caps(tap, caps);
  }

  static const char *sample_with_meta(Tap &tap, void *meta, FelPixelSample &result) {
    const bool planar = tap.format == FelPixelFormat::I420;
    const bool ten_bit = tap.format == FelPixelFormat::P010;
    const unsigned step = ten_bit ? 2 : 1;
    for (unsigned plane = 0; plane < (planar ? 3u : 2u); ++plane) {
      fel_gst::MapInfo map{};
      void *data = nullptr;
      int stride = 0;
      if (!tap.api.map_plane(meta, plane, &map, &data, &stride, fel_gst::map_read)) return "meta-map-failed";
      const auto *pixels = static_cast<const uint8_t *>(data);
      const unsigned w = plane ? (tap.width + 1) / 2 : tap.width;
      const unsigned h = plane ? (tap.height + 1) / 2 : tap.height;
      const unsigned pitch = plane && !planar ? step * 2 : step;
      bool ok = fel_sample_plane(result.planes[plane], map.data, map.size, pixels, stride, w, h, pitch, 0, ten_bit);
      if (ok && plane && !planar)
        ok = fel_sample_plane(result.planes[2], map.data, map.size, pixels, stride, w, h, pitch, step, ten_bit);
      tap.api.unmap_plane(meta, plane, &map);
      if (!ok) return "meta-layout-outside-buffer";
    }
    result.layout = "video-meta";
    return result.layout;
  }

  static const char *sample_default_i420(Tap &tap, void *buffer, unsigned memories, FelPixelSample &result) {
    // At these alignments the documented I420 strides equal the visible widths.
    // Unknown padding, opaque handles and differently sized buffers must never
    // be read as if they were standard pixel storage.
    if (tap.format != FelPixelFormat::I420 || tap.width % 8 || tap.height % 2 || memories != 1)
      return "no-meta-layout-unknown";
    const unsigned w = tap.width, h = tap.height;
    const size_t y = size_t(w) * h, uv = y / 4, expected = y + 2 * uv;
    if (tap.sample.pixel_bytes != expected) return "i420-size-mismatch";
    fel_gst::MapInfo map{};
    if (!tap.api.map_buffer(buffer, &map, fel_gst::map_read)) return "i420-map-failed";
    const bool ok = map.data && map.size == expected &&
      fel_sample_plane(result.planes[0], map.data, map.size, map.data, w, w, h, 1, 0, false) &&
      fel_sample_plane(result.planes[1], map.data, map.size, map.data + y, w / 2, w / 2, h / 2, 1, 0, false) &&
      fel_sample_plane(result.planes[2], map.data, map.size, map.data + y + uv, w / 2, w / 2, h / 2, 1, 0, false);
    tap.api.unmap_buffer(buffer, &map);
    if (!ok) return "i420-mapped-layout-mismatch";
    result.layout = "i420-default";
    return result.layout;
  }

  static const char *sample_pixels(Tap &tap, void *buffer, unsigned memories, bool system,
                                  FelPixelSample &result) {
    if (!system) return memories ? "non-system-memory" : "no-memory";
    if (tap.format == FelPixelFormat::Unknown) return "caps-not-linear-yuv";
    if (tap.width < 8 || tap.height < 8 || tap.width > 16384 || tap.height > 16384)
      return "invalid-dimensions";
    if (!tap.api.video_meta) return "video-meta-api-missing";
    void *meta = tap.api.video_meta(buffer);
    tap.sample.video_meta = meta != nullptr;
    return meta ? sample_with_meta(tap, meta, result) : sample_default_i420(tap, buffer, memories, result);
  }

  static void record(Tap &tap, void *buffer) {
    if (!buffer) return;
    auto &s = tap.sample;
    ++s.buffers;
    const auto *header = static_cast<const uint8_t *>(buffer);
    std::memcpy(&s.pts, header + offsetof(fel_gst::BufferHead, pts), sizeof s.pts);
    if (tap.timestamps.open()) {
      uint64_t dts, duration;
      std::memcpy(&dts, header + offsetof(fel_gst::BufferHead, dts), sizeof dts);
      std::memcpy(&duration, header + offsetof(fel_gst::BufferHead, duration), sizeof duration);
      const auto elapsed = FelPtsWindow::Clock::now() - tap.origin;
      const auto us = std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
      tap.timestamps.record(s.pts, dts, duration, tap.api.buffer_flags(buffer), uint64_t(us));
    }
    // Pick by media PTS at both pads. Buffer counts differ
    // when a renderer probe attaches late. A 50 ms window covers one or two
    // frames per second on the 23.976 fps test remux.
    const bool timed = s.pts != UINT64_MAX && s.pts % UINT64_C(1000000000) < UINT64_C(50000000);
    if (s.buffers != 1 && (!timed || s.pts == tap.last_pixel_pts)) return;
    tap.last_pixel_pts = s.pts;
    const auto &a = tap.api;
    const unsigned memories = a.memory_count(buffer);
    bool system = memories != 0, dma = false;
    for (unsigned i = 0; i < memories; ++i) {
      void *memory = a.peek_memory(buffer, i);
      system &= a.memory_is(memory, "SystemMemory") != 0;
      dma |= a.memory_is(memory, "dmabuf") != 0;
    }
    std::snprintf(s.memory, sizeof s.memory, "%s", system ? "system" : dma ? "dmabuf" : memories ? "opaque" : "none");
    FelPixelSample result;
    result.pts = s.pts;
    result.width = tap.width;
    result.height = tap.height;
    result.format = tap.format;
    s.pixel_bytes = a.buffer_size(buffer);
    s.video_meta = false;
    s.pixel_status = sample_pixels(tap, buffer, memories, system, result);
    s.y_min = result.layout ? int(result.planes[0].low) : -1;
    s.y_max = result.layout ? int(result.planes[0].high) : -1;
    if (result.layout && result.pts != UINT64_MAX && s.pixel_count < s.pixels.size())
      s.pixels[s.pixel_count++] = result;
  }

  static void list_finalized(void *context, void *) {
    std::unique_ptr<std::shared_ptr<std::atomic<bool>>> live(
        static_cast<std::shared_ptr<std::atomic<bool>> *>(context));
    (*live)->store(false, std::memory_order_release);
  }

  static void observe_list(Tap &tap, void *list) {
    // Default GstPad chaining may replay members as individual buffers.
    tap.list_live.reset();
    tap.list_next = tap.list_count = 0;
    const unsigned count = tap.api.list_length(list);
    try {
      tap.list_members.resize(count);
      tap.list_live = std::make_shared<std::atomic<bool>>(true);
    }
    catch (const std::bad_alloc &) { return; }
    auto *live = new (std::nothrow) std::shared_ptr<std::atomic<bool>>(tap.list_live);
    if (!live) { tap.list_live.reset(); return; }
    tap.api.weak_ref(list, list_finalized, live);
    for (unsigned i = 0; i < count; ++i) {
      void *buffer = tap.api.list_buffer(list, i);
      tap.list_members[tap.list_count++] = buffer;
      record(tap, buffer);
    }
  }

  static int observe(void *pad, void *info, void *context) {
    const auto hold = *static_cast<std::shared_ptr<Tap> *>(context);
    auto &tap = *hold;
    fel_gst::ProbeInfo head;
    std::memcpy(&head, info, sizeof head);
    if (!head.data) return fel_gst::probe_ok;
    const bool event = head.type & fel_gst::event_downstream;
    if (tap.early_discovery_attempts.load(std::memory_order_relaxed) < 4) {
      if (!event) tap.early_discovery_attempts.fetch_add(1, std::memory_order_relaxed);
      if (auto owner = tap.decoder_owner.lock()) owner->discover_renderer(pad);
    }
    std::lock_guard<std::mutex> lock(tap.lock);
    if (head.type & fel_gst::event_downstream) inspect_event(tap, head.data);
    else if (head.type & fel_gst::buffer_list) observe_list(tap, head.data);
    else if (head.type & fel_gst::buffer) {
      if (tap.list_live && tap.list_live->load(std::memory_order_acquire) &&
          tap.list_next < tap.list_count && tap.list_members[tap.list_next] == head.data) {
        if (++tap.list_next == tap.list_count) tap.list_live.reset();
      } else {
        tap.list_live.reset();
        record(tap, head.data);
      }
    }
    return fel_gst::probe_ok;
  }

  static void release(void *context) { delete static_cast<std::shared_ptr<Tap> *>(context); }

  void attach(void *pad, void *sink) {
    for (const auto &w : watches) if (w.pad == pad) return;
    for (auto &w : watches) {
      if (w.pad) continue;
      try { w.tap = std::make_shared<Tap>(api, origin); }
      catch (const std::bad_alloc &) { return; }
      if (!sink) w.tap->decoder_owner = shared_from_this();
      auto *context = new (std::nothrow) std::shared_ptr<Tap>(w.tap);
      if (!context) { w.tap.reset(); return; }
      if (void *caps = api.current_caps(pad)) {
        inspect_caps(*w.tap, caps);
        api.mini_unref(caps);
      }
      w.hook = api.add(pad, fel_gst::buffer | fel_gst::buffer_list | fel_gst::event_downstream,
                       observe, context, release);
      if (!w.hook) { w.tap.reset(); return; }
      w.pad = api.ref(pad);
      if (sink) {
        w.sink = api.ref(sink);
        renderer_attached = true;
      }
      std::printf("[fel-out] probe attached side=%s element=%s\n",
                  sink ? "renderer" : "decoder", api.type_name(sink ? sink : decoder));
      std::fflush(stdout);
      return;
    }
  }

  static int next_src(void *, void *pad, void *data) {
    auto &next = *static_cast<NextPads *>(data);
    ++next.count;
    next.route.probe->follow(next.route, pad, false);
    return 1;
  }

  static int decoder_src(void *, void *pad, void *data) {
    auto &route = *static_cast<Route *>(data);
    if (!route.stats) route.probe->attach(pad, nullptr);
    route.probe->follow(route, pad, false);
    return 1;
  }

  // Pads in bins may be forwarded through both a ghost pad and its proxy.
  void follow(Route &route, void *pad, bool sink_side) {
    if (route.count == route.visited.size() ||
        std::find(route.visited.begin(), route.visited.begin() + route.count, pad) !=
          route.visited.begin() + route.count) return;
    route.visited[route.count++] = api.ref(pad);
    if (!sink_side) {
      if (void *peer = api.peer(pad)) { follow(route, peer, true); api.unref(peer); }
    } else if (api.is_a(pad, api.ghost_type())) {
      if (void *target = api.ghost_target(pad)) { follow(route, target, true); api.unref(target); }
    } else if (api.is_a(pad, api.proxy_type())) {
      if (void *proxy = api.proxy_internal(pad)) { follow(route, proxy, false); api.unref(proxy); }
    } else if (void *element = api.parent_element(pad)) {
      NextPads next{route, 0};
      api.foreach_src(element, next_src, &next);
      const char *klass = api.metadata(element, "klass");
      if (!next.count && ((api.base_sink_type && api.is_a(element, api.base_sink_type())) ||
                          (klass && std::strstr(klass, "Sink")))) {
        if (route.stats) sample_sink(*route.stats, element);
        else attach(pad, element);
      }
      api.unref(element);
    }
  }

  void discover_renderer(void *src) {
    if (renderer_attached) return;
    // The source data probe runs before the first buffer is delivered to its
    // peer. If the worker is already inspecting the graph, leave it to that
    // pass and retry on the next buffer without blocking the streaming thread.
    std::unique_lock<std::mutex> guard(lock, std::try_to_lock);
    if (!guard.owns_lock() || renderer_attached) return;
    Route route(this);
    follow(route, src, false);
  }

  void sample_sink(SinkStats &stats, void *sink) {
    if (!sink || !api.sink_stats || !api.base_sink_type || !api.is_a(sink, api.base_sink_type()) ||
        stats.count == stats.counted.size() ||
        std::find(stats.counted.begin(), stats.counted.begin() + stats.count, sink) !=
          stats.counted.begin() + stats.count) return;
    stats.counted[stats.count++] = sink;
    if (void *s = api.sink_stats(sink)) {
      uint64_t rendered, dropped;
      if (api.get_u64(s, "rendered", &rendered) && api.get_u64(s, "dropped", &dropped)) {
        stats.out.sink_stats = true;
        stats.out.rendered += rendered;
        stats.out.dropped += dropped;
      }
      api.free_structure(s);
    }
  }

  static void accumulate(FelOutputSample &dst, FelOutputSample &s) {
    ++dst.pads;
    dst.buffers += s.buffers;
    dst.gaps += s.gaps;
    if (s.pts != UINT64_MAX && (dst.pts == UINT64_MAX || s.pts > dst.pts)) dst.pts = s.pts;
    if (s.caps[0]) std::memcpy(dst.caps, s.caps, sizeof dst.caps);
    if (s.memory[0]) std::memcpy(dst.memory, s.memory, sizeof dst.memory);
    if (s.buffers) {
      dst.y_min = s.y_min;
      dst.y_max = s.y_max;
      dst.pixel_status = s.pixel_status;
      dst.pixel_bytes = s.pixel_bytes;
      dst.video_meta = s.video_meta;
    }
    for (unsigned i = 0; i < s.pixel_count && dst.pixel_count < dst.pixels.size(); ++i)
      dst.pixels[dst.pixel_count++] = s.pixels[i];
    s.pixel_count = 0;
  }

public:
  explicit FelOutputProbe(bool diagnostics) : detailed(diagnostics) {}

  ~FelOutputProbe() {
    for (const auto &w : watches) {
      if (!w.pad) continue;
      api.remove(w.pad, w.hook);
      api.unref(w.pad);
      if (w.sink) api.unref(w.sink);
    }
    if (decoder) api.unref(decoder);
  }

  bool init(void *gst) {
    auto &a = api;
    if (!(load(gst, a.ref, "gst_object_ref") && load(gst, a.unref, "gst_object_unref") &&
          load(gst, a.foreach_src, "gst_element_foreach_src_pad") && load(gst, a.peer, "gst_pad_get_peer") &&
          load(gst, a.parent_element, "gst_pad_get_parent_element") &&
          load(gst, a.ghost_type, "gst_ghost_pad_get_type") && load(gst, a.ghost_target, "gst_ghost_pad_get_target") &&
          load(gst, a.proxy_type, "gst_proxy_pad_get_type") && load(gst, a.proxy_internal, "gst_proxy_pad_get_internal") &&
          load(gst, a.is_a, "g_type_check_instance_is_a") && load(gst, a.type_name, "g_type_name_from_instance") &&
          load(gst, a.metadata, "gst_element_get_metadata") &&
          load(gst, a.get_u64, "gst_structure_get_uint64") &&
          load(gst, a.free_structure, "gst_structure_free"))) return false;
    if (detailed && !(load(gst, a.add, "gst_pad_add_probe") && load(gst, a.remove, "gst_pad_remove_probe") &&
          load(gst, a.str, "gst_structure_get_string") && load(gst, a.structure_name, "gst_structure_get_name") &&
          load(gst, a.get_int, "gst_structure_get_int") &&
          load(gst, a.event_structure, "gst_event_get_structure") && load(gst, a.parse_caps, "gst_event_parse_caps") &&
          load(gst, a.caps_structure, "gst_caps_get_structure") && load(gst, a.caps_size, "gst_caps_get_size") &&
          load(gst, a.current_caps, "gst_pad_get_current_caps") && load(gst, a.mini_unref, "gst_mini_object_unref") &&
          load(gst, a.caps_features, "gst_caps_get_features") && load(gst, a.feature, "gst_caps_features_contains") &&
          load(gst, a.list_length, "gst_buffer_list_length") && load(gst, a.list_buffer, "gst_buffer_list_get") &&
          load(gst, a.weak_ref, "gst_mini_object_weak_ref") && load(gst, a.memory_count, "gst_buffer_n_memory") &&
          load(gst, a.peek_memory, "gst_buffer_peek_memory") && load(gst, a.memory_is, "gst_memory_is_type") &&
          load(gst, a.buffer_size, "gst_buffer_get_size") && load(gst, a.buffer_flags, "gst_buffer_get_flags") &&
          load(gst, a.map_buffer, "gst_buffer_map") &&
          load(gst, a.unmap_buffer, "gst_buffer_unmap"))) return false;
    // The callbacks may still be unwinding when the probes are removed.
    const int flags = RTLD_LAZY | RTLD_LOCAL | RTLD_NODELETE;
    if (void *base = dlopen("libgstbase-1.0.so.0", flags)) {
      load(base, a.base_sink_type, "gst_base_sink_get_type");
      load(base, a.sink_stats, "gst_base_sink_get_stats");
      dlclose(base);
    }
    if (!detailed) return a.base_sink_type && a.sink_stats;
    if (void *video = dlopen("libgstvideo-1.0.so.0", flags)) {
      if (!(load(video, a.video_meta, "gst_buffer_get_video_meta") &&
            load(video, a.map_plane, "gst_video_meta_map") &&
            load(video, a.unmap_plane, "gst_video_meta_unmap"))) a.video_meta = nullptr;
      dlclose(video);
    }
    return true;
  }

  void watch_decoder(void *element) {
    std::lock_guard<std::mutex> guard(lock);
    if (decoder) return;
    decoder = api.ref(element);
    if (!detailed) return;
    Route route(this);
    api.foreach_src(decoder, decoder_src, &route);
  }

  void log_timestamps(unsigned session, const char *mode, bool finish = false) {
    std::lock_guard<std::mutex> guard(lock);
    for (unsigned pad = 0; pad < watches.size(); ++pad) {
      const auto &w = watches[pad];
      if (!w.pad) continue;
      auto &trace = w.tap->timestamps;
      unsigned begin, end;
      const char *reason = nullptr;
      {
        std::lock_guard<std::mutex> buffer_lock(w.tap->lock);
        if (finish && trace.open()) trace.end_reason = "session-end";
        if (!trace.end_emitted && trace.end_reason) {
          reason = trace.end_reason;
          trace.end_emitted = true;
        }
        begin = trace.emitted;
        end = trace.count;
        trace.emitted = end;
      }
      // Captured entries are append-only and never change after publication.
      const char *side = w.sink ? "renderer" : "dec";
      trace.print(begin, end, session, mode, side, pad + 1);
      if (reason) std::printf("[fel-pts] session=%u mode=%s side=%s pad=%u end=%s count=%u\n",
                               session, mode, side, pad + 1, reason, end);
    }
    std::fflush(stdout);
  }

  FelOutputStats samples() {
    std::lock_guard<std::mutex> guard(lock);
    FelOutputStats out;
    out.status = "waiting for GstLXVideoDec";
    if (!decoder) return out;
    SinkStats stats(out);
    // In the lightweight mode, read sink counters without installing pad probes.
    Route route(this, detailed ? nullptr : &stats);
    api.foreach_src(decoder, decoder_src, &route);
    if (!detailed) return out;
    for (const auto &w : watches) {
      if (!w.pad) continue;
      {
        std::lock_guard<std::mutex> buffer_lock(w.tap->lock);
        accumulate(w.sink ? out.renderer : out.decoder, w.tap->sample);
      }
      sample_sink(stats, w.sink);
    }
    out.status = !out.decoder.pads ? "no GstLXVideoDec source pads" :
                 !out.renderer.pads ? "no linked video renderer exposed" : "decoder and renderer probes attached";
    return out;
  }
};

#endif
