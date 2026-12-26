#ifndef NV_FEL_OUTPUT_PROBE_H
#define NV_FEL_OUTPUT_PROBE_H

#include "fel_gst_abi.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <memory>
#include <mutex>
#include <new>

struct FelOutputSample {
  uint64_t buffers = 0, gaps = 0, pts = UINT64_MAX;
  unsigned pads = 0;
  char caps[80] = "", memory[16] = "";
  int y_min = -1, y_max = -1;
};

struct FelOutputStats {
  const char *status = "GStreamer output probe unavailable";
  FelOutputSample decoder, renderer;
  uint64_t rendered = 0, dropped = 0;
  bool sink_stats = false;
};

/* Read-only: follow the decoder's actual GStreamer links. Tunnelled firmware
 * may expose no source data or video sink; that is reported as unavailable. */
class FelOutputProbe {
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
    bool linear = false, sixteen = false;
    int width = 0, height = 0;
    std::shared_ptr<std::atomic<bool>> list_live;
    std::array<void *, 64> list_members{};
    unsigned list_next = 0, list_count = 0;
    explicit Tap(Api a) : api(a) {}
  };
  struct Watch {
    void *pad = nullptr, *sink = nullptr;
    unsigned long hook = 0;
    std::shared_ptr<Tap> tap;
  };
  struct Route {
    FelOutputProbe *probe;
    std::array<void *, 64> visited{};
    unsigned count = 0;
    explicit Route(FelOutputProbe *value) : probe(value) {}
    ~Route() { for (unsigned i = 0; i < count; ++i) probe->api.unref(visited[i]); }
  };
  struct NextPads {
    Route &route;
    unsigned count;
  };

  Api api{};
  std::mutex lock;
  void *decoder = nullptr;
  std::array<Watch, 12> watches;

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
    tap.sixteen = format && !std::strcmp(format, "P010_10LE");
    tap.linear = type && !std::strcmp(type, "video/x-raw") && a.feature(features, "memory:SystemMemory") &&
                 format && (tap.sixteen || !std::strcmp(format, "NV12") || !std::strcmp(format, "I420"));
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

  static void sample_luma(Tap &tap, void *buffer) {
    if (!tap.linear || !tap.api.video_meta || tap.width < 8 || tap.height < 8 ||
        tap.width > 16384 || tap.height > 16384) return;
    void *meta = tap.api.video_meta(buffer);
    if (!meta) return;
    fel_gst::MapInfo map{};
    void *plane = nullptr;
    int stride = 0;
    if (!tap.api.map_plane(meta, 0, &map, &plane, &stride, fel_gst::map_read)) return;
    const unsigned step = tap.sixteen ? 2 : 1;
    const auto start = reinterpret_cast<uintptr_t>(map.data);
    const auto base = reinterpret_cast<uintptr_t>(plane);
    const size_t row = size_t(tap.width) * step;
    if (plane && base >= start && base - start <= map.size && stride > 0 && size_t(stride) >= row &&
        uint64_t(tap.height - 1) * stride + row <= map.size - (base - start)) {
      int low = 1023, high = 0;
      for (int y = 1; y <= 7; ++y) {
        const auto *line = static_cast<const uint8_t *>(plane) + (size_t(tap.height) * y / 8) * stride;
        for (int x = 1; x <= 7; ++x) {
          const auto *pixel = line + (size_t(tap.width) * x / 8) * step;
          const int value = tap.sixteen ? ((unsigned(pixel[1]) << 8) | pixel[0]) >> 6 : pixel[0];
          low = std::min(low, value);
          high = std::max(high, value);
        }
      }
      tap.sample.y_min = low;
      tap.sample.y_max = high;
    }
    tap.api.unmap_plane(meta, 0, &map);
  }

  static void record(Tap &tap, void *buffer) {
    if (!buffer) return;
    auto &s = tap.sample;
    ++s.buffers;
    std::memcpy(&s.pts, static_cast<const uint8_t *>(buffer) + offsetof(fel_gst::BufferHead, pts), sizeof s.pts);
    if (s.buffers != 1 && s.buffers % 24 != 0) return;
    const auto &a = tap.api;
    const unsigned memories = a.memory_count(buffer);
    bool system = memories != 0, dma = false;
    for (unsigned i = 0; i < memories; ++i) {
      void *memory = a.peek_memory(buffer, i);
      system &= a.memory_is(memory, "SystemMemory") != 0;
      dma |= a.memory_is(memory, "dmabuf") != 0;
    }
    std::snprintf(s.memory, sizeof s.memory, "%s", system ? "system" : dma ? "dmabuf" : memories ? "opaque" : "none");
    s.y_min = s.y_max = -1;
    if (system) sample_luma(tap, buffer);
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
    if (count > tap.list_members.size()) return; // Individual replay can still be counted.
    try { tap.list_live = std::make_shared<std::atomic<bool>>(true); }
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

  static int observe(void *, void *info, void *context) {
    auto &tap = **static_cast<std::shared_ptr<Tap> *>(context);
    fel_gst::ProbeInfo head;
    std::memcpy(&head, info, sizeof head);
    if (!head.data) return fel_gst::probe_ok;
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
      try { w.tap = std::make_shared<Tap>(api); }
      catch (const std::bad_alloc &) { return; }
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
      if (sink) w.sink = api.ref(sink);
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
    route.probe->attach(pad, nullptr);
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
                          (klass && std::strstr(klass, "Sink"))))
        attach(pad, element);
      api.unref(element);
    }
  }

  static void accumulate(FelOutputSample &dst, const FelOutputSample &s) {
    ++dst.pads;
    dst.buffers += s.buffers;
    dst.gaps += s.gaps;
    if (s.pts != UINT64_MAX && (dst.pts == UINT64_MAX || s.pts > dst.pts)) dst.pts = s.pts;
    if (s.caps[0]) std::memcpy(dst.caps, s.caps, sizeof dst.caps);
    if (s.memory[0]) std::memcpy(dst.memory, s.memory, sizeof dst.memory);
    if (s.y_min >= 0) { dst.y_min = s.y_min; dst.y_max = s.y_max; }
  }

public:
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
          load(gst, a.add, "gst_pad_add_probe") && load(gst, a.remove, "gst_pad_remove_probe") &&
          load(gst, a.foreach_src, "gst_element_foreach_src_pad") && load(gst, a.peer, "gst_pad_get_peer") &&
          load(gst, a.parent_element, "gst_pad_get_parent_element") &&
          load(gst, a.ghost_type, "gst_ghost_pad_get_type") && load(gst, a.ghost_target, "gst_ghost_pad_get_target") &&
          load(gst, a.proxy_type, "gst_proxy_pad_get_type") && load(gst, a.proxy_internal, "gst_proxy_pad_get_internal") &&
          load(gst, a.is_a, "g_type_check_instance_is_a") && load(gst, a.type_name, "g_type_name_from_instance") &&
          load(gst, a.metadata, "gst_element_get_metadata") &&
          load(gst, a.str, "gst_structure_get_string") && load(gst, a.structure_name, "gst_structure_get_name") &&
          load(gst, a.get_int, "gst_structure_get_int") && load(gst, a.get_u64, "gst_structure_get_uint64") &&
          load(gst, a.event_structure, "gst_event_get_structure") && load(gst, a.parse_caps, "gst_event_parse_caps") &&
          load(gst, a.caps_structure, "gst_caps_get_structure") && load(gst, a.caps_size, "gst_caps_get_size") &&
          load(gst, a.current_caps, "gst_pad_get_current_caps") && load(gst, a.mini_unref, "gst_mini_object_unref") &&
          load(gst, a.caps_features, "gst_caps_get_features") && load(gst, a.feature, "gst_caps_features_contains") &&
          load(gst, a.list_length, "gst_buffer_list_length") && load(gst, a.list_buffer, "gst_buffer_list_get") &&
          load(gst, a.weak_ref, "gst_mini_object_weak_ref") && load(gst, a.memory_count, "gst_buffer_n_memory") &&
          load(gst, a.peek_memory, "gst_buffer_peek_memory") && load(gst, a.memory_is, "gst_memory_is_type") &&
          load(gst, a.free_structure, "gst_structure_free"))) return false;
    // The callbacks may still be unwinding when the probes are removed.
    const int flags = RTLD_LAZY | RTLD_LOCAL | RTLD_NODELETE;
    if (void *base = dlopen("libgstbase-1.0.so.0", flags)) {
      load(base, a.base_sink_type, "gst_base_sink_get_type");
      load(base, a.sink_stats, "gst_base_sink_get_stats");
      dlclose(base);
    }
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
    Route route(this);
    api.foreach_src(decoder, decoder_src, &route);
  }

  FelOutputStats samples() {
    std::lock_guard<std::mutex> guard(lock);
    FelOutputStats out;
    out.status = "waiting for GstLXVideoDec";
    if (!decoder) return out;
    Route route(this);
    api.foreach_src(decoder, decoder_src, &route);
    std::array<void *, 12> counted{};
    unsigned count = 0;
    for (const auto &w : watches) {
      if (!w.pad) continue;
      {
        std::lock_guard<std::mutex> buffer_lock(w.tap->lock);
        accumulate(w.sink ? out.renderer : out.decoder, w.tap->sample);
      }
      if (!w.sink || !api.sink_stats || !api.base_sink_type || !api.is_a(w.sink, api.base_sink_type()) ||
          std::find(counted.begin(), counted.begin() + count, w.sink) != counted.begin() + count) continue;
      counted[count++] = w.sink;
      if (void *s = api.sink_stats(w.sink)) {
        uint64_t rendered, dropped;
        if (api.get_u64(s, "rendered", &rendered) && api.get_u64(s, "dropped", &dropped)) {
          out.sink_stats = true;
          out.rendered += rendered;
          out.dropped += dropped;
        }
        api.free_structure(s);
      }
    }
    out.status = !out.decoder.pads ? "no GstLXVideoDec source pads" :
                 !out.renderer.pads ? "no linked video renderer exposed" : "decoder and renderer probes attached";
    return out;
  }
};

#endif
