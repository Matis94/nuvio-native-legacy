#ifndef NV_FEL_PARSER_RELAY_H
#define NV_FEL_PARSER_RELAY_H

#include "fel_au_bridge.h"
#include "fel_gst_abi.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <memory>
#include <new>

/* The parser remains linked. For C its input probe forwards validated
 * complete AUs through the parser's source pad to the existing DV bin. */
class FelParserRelay {
  using Callback = int (*)(void *, void *, void *);
  struct Api {
    void *(*get_pad)(void *, const char *);
    void *(*peer)(void *);
    void *(*parent_element)(void *);
    void (*unref)(void *);
    int (*is_linked)(void *);
    unsigned long (*add)(void *, unsigned, Callback, void *, void (*)(void *));
    void (*remove)(void *, unsigned long);
    void *(*mini_ref)(void *);
    void (*mini_unref)(void *);
    int (*push)(void *, void *);
    int (*push_list)(void *, void *);
    int (*push_event)(void *, void *);
    unsigned (*list_length)(void *);
    void *(*sticky)(void *, unsigned, unsigned);
    int (*store_sticky)(void *, void *);
    void (*parse_caps)(void *, void **);
    void *(*copy_caps)(const void *);
    int (*fixed_caps)(const void *);
    void *(*structure)(void *, unsigned);
    int (*is_named)(const void *, const char *);
    void (*remove_field)(void *, const char *);
    void (*set_fields)(void *, const char *, ...);
    unsigned (*get_seqnum)(void *);
    void (*set_seqnum)(void *, unsigned);
    void *(*new_caps)(void *);
    size_t string_type, int_type, bool_type;
  };

  struct State {
    Api api{};
    void *src = nullptr, *destination = nullptr;
    std::atomic<const char *> error{nullptr};
    std::atomic<bool> primed{false}, normalized{false};
    bool diagnostics = false;
#ifdef NV_WEBOS5_BX_FEL_TRIAL
    bool bx_omx = false;
#endif
    uint64_t buffers = 0; // Diagnostic count, updated only by the serialized input probe.

    ~State() {
      if (destination) api.unref(destination);
      if (src) api.unref(src);
    }

    void fail(const char *why) {
      const char *empty = nullptr;
      if (error.compare_exchange_strong(empty, why)) {
        std::printf("[fel-relay] C invalid: %s\n", why);
        std::fflush(stdout);
      }
    }

    bool linked() const {
      void *peer = api.peer(src);
      const bool match = peer == destination;
      if (peer) api.unref(peer);
      return match;
    }
  };

  std::shared_ptr<State> state = std::make_shared<State>();
  void *sink = nullptr;
  unsigned long hook = 0;

  template<class T>
  static bool load(void *gst, T &fn, const char *name) {
    fn = reinterpret_cast<T>(dlsym(gst, name));
    return fn != nullptr;
  }

  static unsigned event_type(void *event) {
    unsigned type;
    std::memcpy(&type, static_cast<const uint8_t *>(event) + offsetof(fel_gst::EventHead, type), sizeof type);
    return type;
  }

  // push_event takes ownership. Its input is either a sticky-event reference
  // or a reference taken by the probe before dropping the original event.
  static bool forward_event(State &s, void *event, unsigned type) {
    auto &a = s.api;
    if (type != fel_gst::caps) return a.push_event(s.src, event);
    void *input = nullptr;
    a.parse_caps(event, &input);
    if (!input || !a.fixed_caps(input) || !a.is_named(a.structure(input, 0), "video/x-h265")) {
      a.mini_unref(event);
      return false;
    }
    void *caps = a.copy_caps(input);
    void *description = a.structure(caps, 0);
    a.remove_field(description, "codec_data");
    a.set_fields(description, "stream-format", a.string_type, "byte-stream",
                 "alignment", a.string_type, "au", "parsed", a.bool_type, 1,
                 "width", a.int_type, 3840, "height", a.int_type, 2160,
                 "dolby-vision", a.bool_type, 1, "dolby-vision-profile", a.int_type, 8,
                 static_cast<const char *>(nullptr));
    void *replacement = a.new_caps(caps);
    a.set_seqnum(replacement, a.get_seqnum(event));
    a.mini_unref(caps);
    a.mini_unref(event);
    const bool accepted = a.push_event(s.src, replacement);
    s.normalized = accepted;
    std::printf("[fel-relay] C caps byte-stream/au P8 accepted=%d\n", int(accepted));
    std::fflush(stdout);
    return accepted;
  }

  static bool prime(State &s, void *pad) {
    if (s.primed) return true;
    const unsigned start_events[] = {fel_gst::stream_start, fel_gst::caps, fel_gst::segment};
    for (unsigned type : start_events) {
      void *sent = s.api.sticky(s.src, type, 0);
      if (sent && (type != fel_gst::caps || s.normalized)) {
        s.api.mini_unref(sent);
        continue;
      }
      void *event = s.api.sticky(pad, type, 0);
      if (event && sent) s.api.mini_unref(sent);
      if (!event) event = sent;
      if (!event || !forward_event(s, event, type)) return false;
    }
    s.primed = true;
    return true;
  }

  static int relay(void *pad, void *info, void *context) {
    const auto hold = *static_cast<std::shared_ptr<State> *>(context);
    auto &s = *hold;
    fel_gst::ProbeInfo head;
    std::memcpy(&head, info, sizeof head);
    if (!head.data) return fel_gst::probe_ok;
    if (s.error || !s.linked()) {
#ifdef NV_WEBOS5_BX_FEL_TRIAL
      if (s.bx_omx) s.fail("parser source no longer leads to the selected omxh265dec");
      else
#endif
      s.fail("parser source no longer leads to the selected GstDVBin");
      return fel_gst::probe_drop;
    }
    if (head.type & fel_gst::event_downstream) {
      const unsigned type = event_type(head.data);
      if (type == fel_gst::stream_start || type == fel_gst::flush_stop) {
        s.primed = false;
        s.normalized = false;
      }
      if (type & fel_gst::event_sticky) s.api.store_sticky(pad, head.data);
      if (!forward_event(s, s.api.mini_ref(head.data), type) &&
          (type == fel_gst::caps || type == fel_gst::stream_start || type == fel_gst::segment)) {
#ifdef NV_WEBOS5_BX_FEL_TRIAL
        if (s.bx_omx) s.fail("omxh265dec rejected a required parser relay event");
        else
#endif
        s.fail("GstDVBin rejected a required parser relay event");
      }
      return fel_gst::probe_drop;
    }

    int flow = fel_gst::flow_not_negotiated;
    if (prime(s, pad)) {
      const bool list = head.type & fel_gst::buffer_list;
      if (s.diagnostics) {
        s.buffers += list ? s.api.list_length(head.data) : 1;
        if (s.buffers <= 8 || s.buffers % 240 == 0) {
          std::printf("[fel-relay] C whole=%llu from GstH265Parse:src\n", (unsigned long long)s.buffers);
          std::fflush(stdout);
        }
      }
      // The push takes ownership of the original data. HANDLED tells the
      // parser's sink pad that no chain call or additional unref is needed.
      flow = list ? s.api.push_list(s.src, head.data) : s.api.push(s.src, head.data);
    } else {
      s.api.mini_unref(head.data);
      s.fail("parser relay is missing STREAM_START, CAPS or SEGMENT");
    }
    if (flow != fel_gst::flow_ok && flow != fel_gst::flow_flushing) {
      std::printf("[fel-relay] C downstream flow=%d\n", flow);
#ifdef NV_WEBOS5_BX_FEL_TRIAL
      if (s.bx_omx) s.fail("omxh265dec refused a relayed AU");
      else
#endif
      s.fail("GstDVBin refused a relayed AU");
    }
    void *none = nullptr;
    auto *bytes = static_cast<uint8_t *>(info);
    std::memcpy(bytes + offsetof(fel_gst::ProbeInfo, data), &none, sizeof none);
    std::memcpy(bytes + offsetof(fel_gst::ProbeWithFlow, abi), &flow, sizeof flow);
    return fel_gst::probe_handled;
  }

  static void release(void *context) { delete static_cast<std::shared_ptr<State> *>(context); }

public:
  ~FelParserRelay() {
    if (hook) state->api.remove(sink, hook);
    if (sink) state->api.unref(sink);
  }

  bool init(void *gst, bool diagnostics) {
    state->diagnostics = diagnostics;
    auto &a = state->api;
    size_t (*type_from_name)(const char *) = nullptr;
    if (!(load(gst, a.get_pad, "gst_element_get_static_pad") && load(gst, a.peer, "gst_pad_get_peer") &&
          load(gst, a.parent_element, "gst_pad_get_parent_element") && load(gst, a.unref, "gst_object_unref") &&
          load(gst, a.is_linked, "gst_pad_is_linked") && load(gst, a.add, "gst_pad_add_probe") &&
          load(gst, a.remove, "gst_pad_remove_probe") && load(gst, a.mini_ref, "gst_mini_object_ref") &&
          load(gst, a.mini_unref, "gst_mini_object_unref") && load(gst, a.push, "gst_pad_push") &&
          load(gst, a.push_list, "gst_pad_push_list") && load(gst, a.push_event, "gst_pad_push_event") &&
          load(gst, a.list_length, "gst_buffer_list_length") && load(gst, a.sticky, "gst_pad_get_sticky_event") &&
          load(gst, a.store_sticky, "gst_pad_store_sticky_event") && load(gst, a.parse_caps, "gst_event_parse_caps") &&
          load(gst, a.copy_caps, "gst_mini_object_copy") && load(gst, a.fixed_caps, "gst_caps_is_fixed") &&
          load(gst, a.structure, "gst_caps_get_structure") && load(gst, a.is_named, "gst_structure_has_name") &&
          load(gst, a.remove_field, "gst_structure_remove_field") && load(gst, a.set_fields, "gst_structure_set") &&
          load(gst, a.get_seqnum, "gst_event_get_seqnum") && load(gst, a.set_seqnum, "gst_event_set_seqnum") &&
          load(gst, a.new_caps, "gst_event_new_caps") && load(gst, type_from_name, "g_type_from_name"))) return false;
    a.string_type = type_from_name("gchararray");
    a.int_type = type_from_name("gint");
    a.bool_type = type_from_name("gboolean");
    return a.string_type && a.int_type && a.bool_type;
  }

  // Called on the Feed worker before submitting the first video AU.
#ifdef NV_WEBOS5_BX_FEL_TRIAL
  bool arm(void *parser, void *dv_bin, FelAuBridge &bridge, bool bx_omx = false) {
#else
  bool arm(void *parser, void *dv_bin, FelAuBridge &bridge) {
#endif
    auto &s = *state;
    if (s.error) return false;
    if (hook) return true;
    auto &a = s.api;
    void *incoming = a.get_pad(parser, "sink");
    void *outgoing = a.get_pad(parser, "src");
    void *peer = outgoing ? a.peer(outgoing) : nullptr;
    void *target = peer ? a.parent_element(peer) : nullptr;
    const bool direct = target && target == dv_bin && incoming && a.is_linked(incoming);
    if (target) a.unref(target);
    if (!direct) {
      if (incoming) a.unref(incoming);
      if (outgoing) a.unref(outgoing);
      if (peer) a.unref(peer);
      return false;
    }
    sink = incoming;
    s.src = outgoing;
    s.destination = peer;
#ifdef NV_WEBOS5_BX_FEL_TRIAL
    s.bx_omx = bx_omx;
#endif
    auto *context = new (std::nothrow) std::shared_ptr<State>(state);
    if (!context) { s.fail("parser relay allocation failed"); return false; }
    // Register the whole-AU check first so the relay receives the same
    // validated bytes and timing metadata used by the B comparison.
    bridge.attach(parser, "GstH265Parse:sink");
    if (const char *why = bridge.error()) {
      delete context;
      s.fail(why);
      return false;
    }
    hook = a.add(sink, fel_gst::buffer | fel_gst::buffer_list | fel_gst::event_downstream | fel_gst::event_flush,
                 relay, context, release);
    if (!hook) { s.fail("failed to attach the parser relay probe"); return false; }
#ifdef NV_WEBOS5_BX_FEL_TRIAL
    if (s.bx_omx) std::printf("[fel-bx-omx] armed GstH265Parse:src -> omxh265dec:sink before video Feed\n");
    else
#endif
    std::printf("[fel-relay] C armed GstH265Parse:src -> GstDVBin before video Feed\n");
    std::fflush(stdout);
    return true;
  }

  const char *error() const { return state->error.load(); }
};

#endif
