#ifndef NV_FEL_SINK_TRACE_H
#define NV_FEL_SINK_TRACE_H

#include "fel_packet_trace.h"
#include <array>
#include <atomic>
#include <cstring>
#include <dlfcn.h>
#include <memory>
#include <mutex>
#include <new>

/* The adapter links at runtime against the firmware's GStreamer. These
 * layouts and probe values are from its public Gst 1.x headers. The host
 * GStreamer fixture checks the offsets used here against those headers. */
namespace fel_gst {
struct MiniObject {
  size_t type;
  int refcount, lockstate;
  unsigned flags;
  void (*copy)(), (*dispose)(), (*free)();
  unsigned priv_uint;
  void *priv_pointer;
};
struct BufferHead {
  MiniObject mini_object;
  void *pool;
  uint64_t pts;
};
struct MapInfo {
  void *memory;
  int flags;
  uint8_t *data;
  size_t size, maxsize;
  void *user_data[4], *reserved[4];
};
constexpr unsigned buffer = 1u << 4, buffer_list = 1u << 5, event_downstream = 1u << 6;
constexpr int probe_ok = 1, map_read = 1;
}

struct FelSinkStats {
  const char *status;
  FelTraceWindow window;
  bool unavailable;
  explicit FelSinkStats(const char *label = "waiting", bool unavailable = false)
      : status(label), unavailable(unavailable) {}
};

/* Independent, reference-counted callback state: removal may race a buffer
 * already on the streaming thread. The adapter pins the callback code. */
class FelSinkTrace {
  using Probe = int (*)(void *, void *, void *);
  struct Api {
    void *(*get_pad)(void *, const char *) = nullptr;
    unsigned long (*add_probe)(void *, unsigned, Probe, void *, void (*)(void *)) = nullptr;
    void (*remove_probe)(void *, unsigned long) = nullptr;
    void (*unref)(void *) = nullptr;
    void *(*get_event)(void *) = nullptr;
    void *(*get_buffer)(void *) = nullptr;
    void *(*get_buffer_list)(void *) = nullptr;
    unsigned (*list_length)(void *) = nullptr;
    void *(*list_buffer)(void *, unsigned) = nullptr;
    const void *(*event_structure)(void *) = nullptr;
    int (*structure_is)(const void *, const char *) = nullptr;
    void (*event_caps)(void *, void **) = nullptr;
    void *(*caps_structure)(void *, unsigned) = nullptr;
    int (*caps_empty)(const void *) = nullptr;
    const char *(*structure_string)(const void *, const char *) = nullptr;
    const void *(*structure_value)(const void *, const char *) = nullptr;
    void *(*boxed)(const void *) = nullptr;
    size_t (*extract)(void *, size_t, void *, size_t) = nullptr;
    int (*map)(void *, fel_gst::MapInfo *, int) = nullptr;
    void (*unmap)(void *, fel_gst::MapInfo *) = nullptr;
    void (*weak_ref)(void *, void (*)(void *, void *), void *) = nullptr;
    size_t (*buffer_size)(void *) = nullptr;
    unsigned (*buffer_flags)(void *) = nullptr;
  };
  struct State {
    Api api;
    std::mutex lock;
    FelSinkStats stats;
    unsigned id;
    FelTraceDigest anchor;
    unsigned skipped = 0;
    bool awaiting_anchor = false, anchor_missing = false;
    size_t buffer_type = 0;
    bool closed = false;
    std::shared_ptr<std::atomic<bool>> list_live;
    std::array<void *, fel_trace_limit> list_members{};
    unsigned list_next = 0, list_count = 0;
    int length_width = 0; // Default to Annex B before caps are observed.
    explicit State(unsigned id) : id(id) {}
  };

  std::shared_ptr<State> state;
  void *pad = nullptr;
  unsigned long hook = 0;

  static void inspect_caps(State &s, void *event) {
    const void *structure = s.api.event_structure(event);
    if (!structure || !s.api.structure_is(structure, "GstEventCaps")) return;
    void *caps = nullptr;
    s.api.event_caps(event, &caps);
    if (!caps || s.api.caps_empty(caps)) return;
    const void *desc = s.api.caps_structure(caps, 0);
    if (!desc) return;
    const char *format = s.api.structure_string(desc, "stream-format");
    const char *alignment = s.api.structure_string(desc, "alignment");
    const void *config = s.api.structure_value(desc, "codec_data");
    s.length_width = 0;
    if (format && (!std::strcmp(format, "hvc1") || !std::strcmp(format, "hev1"))) {
      s.length_width = -1;
      const void *typed = config;
      size_t value_type = 0;
      if (typed) std::memcpy(&value_type, typed, sizeof value_type);
      if (value_type == s.buffer_type) {
        void *buffer = s.api.boxed(config);
        uint8_t byte = 0;
        if (buffer && s.api.extract(buffer, 21, &byte, 1) == 1)
          s.length_width = (byte & 3) + 1;
      }
    }
    if (s.stats.window.buffers >= fel_trace_limit || s.anchor_missing) return;
    std::printf("[fel-trace] id=%u side=sink caps format=%.16s alignment=%.16s codec_data=%s nalLength=%d\n",
                s.id, format ? format : "unset", alignment ? alignment : "unset",
                config ? "yes" : "no", s.length_width);
    std::fflush(stdout);
  }

  static void inspect_buffer(State &s, void *buffer) {
    auto &window = s.stats.window;
    if (window.buffers >= fel_trace_limit || s.anchor_missing ||
        (s.awaiting_anchor && !s.anchor.nals)) return;
    uint64_t pts = UINT64_MAX;
    std::memcpy(&pts, static_cast<const uint8_t *>(buffer) + offsetof(fel_gst::BufferHead, pts), sizeof pts);
    const size_t size = s.api.buffer_size(buffer);
    const unsigned flags = s.api.buffer_flags(buffer);
    FelTracePacket sample;
    if (s.length_width >= 0 && size && size <= fel_trace_max_bytes) {
      fel_gst::MapInfo map{};
      if (s.api.map(buffer, &map, fel_gst::map_read)) {
        sample = fel_trace_inspect(map.data, map.size, unsigned(s.length_width), window.total);
        s.api.unmap(buffer, &map);
      }
    }
    if (s.awaiting_anchor) {
      // Feed may be seconds ahead of this pad. Compare from the first layer-0
      // payload also recorded by Feed, regardless of timestamp elision.
      const auto &layer = sample.packet.layer[0];
      if (!sample.valid || layer.nals != s.anchor.nals || layer.hash != s.anchor.hash) {
        if (++s.skipped == 1200) {
          s.anchor_missing = true;
          s.stats.status = "anchor not found";
          s.stats.unavailable = true;
          std::printf("[fel-trace] id=%u side=sink anchor=missing skipped=%u\n", s.id, s.skipped);
          std::fflush(stdout);
        }
        return;
      }
      s.awaiting_anchor = false;
      s.stats.status = "aligned";
      std::printf("[fel-trace] id=%u side=sink anchor=matched skipped=%u pts_ns=%llu\n",
                  s.id, s.skipped, (unsigned long long)pts);
      std::fflush(stdout);
    }
    window.record("sink", s.id, pts, size, "gst", flags, sample);
    if (window.buffers == fel_trace_limit) window.summary("sink", s.id);
  }

  static void list_finalized(void *data, void *) {
    std::unique_ptr<std::shared_ptr<std::atomic<bool>>> live(
        static_cast<std::shared_ptr<std::atomic<bool>> *>(data));
    (*live)->store(false, std::memory_order_release);
  }

  static void inspect_list(State &s, void *list) {
    /* GstPad's default chain-list function calls the same sink probes again
     * for each member. Observe the list once, then ignore that replay while
     * the list still owns the original buffers. A weak notification avoids
     * retaining the list or changing the buffers' writability. */
    s.list_live.reset();
    s.list_count = s.list_next = 0;
    try {
      s.list_live = std::make_shared<std::atomic<bool>>(true);
    } catch (const std::bad_alloc &) {
      s.stats.status = "list trace incomplete";
      return;
    }
    auto *live = new (std::nothrow) std::shared_ptr<std::atomic<bool>>(s.list_live);
    if (!live) {
      s.list_live.reset();
      s.stats.status = "list trace incomplete";
      return;
    }
    s.api.weak_ref(list, list_finalized, live);
    const unsigned length = s.api.list_length(list);
    for (unsigned i = 0; i < length && s.stats.window.buffers < fel_trace_limit; ++i) {
      if (void *buffer = s.api.list_buffer(list, i)) {
        s.list_members[s.list_count++] = buffer;
        inspect_buffer(s, buffer);
      }
    }
  }

  static bool repeats_list_member(State &s, void *buffer) {
    if (s.list_live && s.list_live->load(std::memory_order_acquire) &&
        s.list_next < s.list_count && s.list_members[s.list_next] == buffer) {
      if (++s.list_next == s.list_count) s.list_live.reset();
      return true;
    }
    s.list_live.reset();
    return false;
  }

  static int observe(void *, void *info, void *data) {
    auto &s = **static_cast<std::shared_ptr<State> *>(data);
    std::lock_guard<std::mutex> lock(s.lock);
    if (s.closed) return fel_gst::probe_ok;
    unsigned type = 0;
    std::memcpy(&type, info, sizeof type);
    if (type & fel_gst::event_downstream) {
      if (void *event = s.api.get_event(info)) inspect_caps(s, event);
    } else if (s.stats.window.buffers >= fel_trace_limit || s.anchor_missing ||
               (s.awaiting_anchor && !s.anchor.nals)) {
      return fel_gst::probe_ok;
    } else if (type & fel_gst::buffer) {
      if (void *buffer = s.api.get_buffer(info))
        if (!repeats_list_member(s, buffer)) inspect_buffer(s, buffer);
    } else if (type & fel_gst::buffer_list) {
      if (void *list = s.api.get_buffer_list(info)) inspect_list(s, list);
    }
    return fel_gst::probe_ok;
  }

  template<typename Function>
  static bool lookup(void *gst, Function &out, const char *name) {
    out = reinterpret_cast<Function>(dlsym(gst, name));
    return out != nullptr;
  }

  static void free_context(void *data) {
    delete static_cast<std::shared_ptr<State> *>(data);
  }

public:
  ~FelSinkTrace() {
    if (!pad) return;
    {
      std::lock_guard<std::mutex> lock(state->lock);
      state->closed = true;
      if (state->stats.window.buffers < fel_trace_limit) state->stats.window.summary("sink", state->id);
    }
    if (hook) state->api.remove_probe(pad, hook);
    state->api.unref(pad);
  }

  void init(unsigned id, void *gst) {
    try { state = std::make_shared<State>(id); }
    catch (const std::bad_alloc &) { return; }
    auto &s = *state;
    auto &a = s.api;
    size_t (*buffer_type)() = nullptr;
    if (!(
          lookup(gst, a.get_pad, "gst_element_get_static_pad") &&
          lookup(gst, a.add_probe, "gst_pad_add_probe") && lookup(gst, a.remove_probe, "gst_pad_remove_probe") &&
          lookup(gst, a.unref, "gst_object_unref") && lookup(gst, a.get_event, "gst_pad_probe_info_get_event") &&
          lookup(gst, a.get_buffer, "gst_pad_probe_info_get_buffer") &&
          lookup(gst, a.get_buffer_list, "gst_pad_probe_info_get_buffer_list") &&
          lookup(gst, a.list_length, "gst_buffer_list_length") && lookup(gst, a.list_buffer, "gst_buffer_list_get") &&
          lookup(gst, a.event_structure, "gst_event_get_structure") && lookup(gst, a.structure_is, "gst_structure_has_name") &&
          lookup(gst, a.event_caps, "gst_event_parse_caps") && lookup(gst, a.caps_structure, "gst_caps_get_structure") &&
          lookup(gst, a.caps_empty, "gst_caps_is_empty") && lookup(gst, a.structure_string, "gst_structure_get_string") &&
          lookup(gst, a.structure_value, "gst_structure_get_value") && lookup(gst, a.boxed, "g_value_get_boxed") &&
          lookup(gst, buffer_type, "gst_buffer_get_type") && lookup(gst, a.extract, "gst_buffer_extract") &&
          lookup(gst, a.map, "gst_buffer_map") && lookup(gst, a.unmap, "gst_buffer_unmap") &&
          lookup(gst, a.weak_ref, "gst_mini_object_weak_ref") &&
          lookup(gst, a.buffer_size, "gst_buffer_get_size") && lookup(gst, a.buffer_flags, "gst_buffer_get_flags"))) {
      s.stats = FelSinkStats("APIs unavailable", true);
      return;
    }
    s.buffer_type = buffer_type();
  }

  void attach(void *element) {
    if (!state || !state->buffer_type || pad) return;
    std::lock_guard<std::mutex> lock(state->lock);
    pad = state->api.get_pad(element, "sink");
    if (!pad) { state->stats = FelSinkStats("pad unavailable", true); return; }
    auto *context = new (std::nothrow) std::shared_ptr<State>(state);
    if (!context) { state->stats = FelSinkStats("allocation failed", true); return; }
    hook = state->api.add_probe(pad, fel_gst::buffer | fel_gst::buffer_list | fel_gst::event_downstream,
                               observe, context, free_context);
    state->stats = hook ? FelSinkStats("attached") : FelSinkStats("attach failed", true);
    std::printf("[fel-trace] id=%u side=sink status=%s\n", state->id, state->stats.status);
    std::fflush(stdout);
  }

  bool rearm(unsigned id) {
    if (!state) return false;
    std::lock_guard<std::mutex> lock(state->lock);
    if (!hook || state->closed) return false;
    if (state->stats.window.buffers && state->stats.window.buffers < fel_trace_limit)
      state->stats.window.summary("sink", state->id);
    state->id = id;
    state->stats = FelSinkStats("waiting for Feed");
    state->awaiting_anchor = true;
    state->anchor_missing = false;
    state->anchor = FelTraceDigest{};
    state->skipped = 0;
    return true;
  }

  void set_anchor(FelTraceDigest layer0) {
    if (!state) return;
    std::lock_guard<std::mutex> lock(state->lock);
    if (!state->awaiting_anchor || state->anchor.nals) return;
    state->anchor = layer0;
    state->stats.status = "waiting at decoder";
  }

  FelSinkStats samples() const {
    if (!state) return FelSinkStats("unavailable", true);
    std::lock_guard<std::mutex> lock(state->lock);
    return state->stats;
  }
};

#endif
