#ifndef NV_FEL_DECODER_PROBE_H
#define NV_FEL_DECODER_PROBE_H

#include <dlfcn.h>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <new>
#include "fel_sink_trace.h"
#include "fel_au_bridge.h"
#include "fel_output_probe.h"
#include "fel_parser_relay.h"

/* The adapter uses the TV's libraries at runtime. These are the public
 * GType/GValue ABI fields needed to examine GstBin signal arguments. */
class FelDecoderProbe {
  using GType = size_t;
  struct GValue {
    GType type;
    union {
      int integer;
      long long_integer;
      int64_t integer64;
      double floating64;
      void *pointer;
    } data[2];
  };
  struct GSignalInvocationHint;
  using EmissionHook = int (*)(GSignalInvocationHint *, unsigned, const GValue *, void *);
  struct GParamSpecHead {
    void *klass;
    const char *name;
    unsigned flags;
    GType value_type;
  };

  struct Observation {
    void *(*get_object)(const GValue *) = nullptr;
    void *(*find_property)(void *, const char *) = nullptr;
    const char *(*type_name)(void *) = nullptr;
    void (*set_properties)(void *, const char *, ...) = nullptr;
    void (*get_properties)(void *, const char *, ...) = nullptr;
    void *(*ref)(void *) = nullptr;
    void (*unref)(void *) = nullptr;
    void (*gfree)(void *) = nullptr;
    GType string_type = 0;
    bool configure = false;
    std::mutex lock;
    unsigned elements = 0;
    bool dv_layer = false;
    void *video_decoder = nullptr;  // Owned until this startup observer is removed.
    char decoder[64] = "";
    std::shared_ptr<FelSinkTrace> sink;
    std::shared_ptr<FelAuBridge> whole_au;
    std::shared_ptr<FelOutputProbe> output;
    std::shared_ptr<FelParserRelay> relay;
    void *parser = nullptr, *dv_bin = nullptr;
  };

  void *gst = nullptr;
  unsigned signal = 0;
  unsigned long hook = 0;
  void (*remove_hook)(unsigned, unsigned long) = nullptr;
  Observation *result = nullptr;  // Owned by the signal hook.
  std::shared_ptr<FelSinkTrace> sink;
  std::shared_ptr<FelAuBridge> whole_au;
  std::shared_ptr<FelOutputProbe> output;
  std::shared_ptr<FelParserRelay> relay;
  mutable std::mutex lifetime;
  const char *status = "GStreamer not initialized in app";
  bool unavailable = false, before_load = false;

  template<typename T>
  bool lookup(T &out, const char *name) {
    out = reinterpret_cast<T>(dlsym(gst, name));
    return out != nullptr;
  }

  static bool writable_string(const void *pspec, GType string_type) {
    if (!pspec || !string_type) return false;
    GParamSpecHead spec;
    std::memcpy(&spec, pspec, sizeof spec);
    // G_PARAM_READABLE | G_PARAM_WRITABLE, with G_PARAM_CONSTRUCT_ONLY clear.
    return spec.value_type == string_type && (spec.flags & 11u) == 3u;
  }

  static bool layer_values(Observation *o, void *element, const char *type, const char *phase,
                           bool apply = false) {
    char *shvc = nullptr, *dv = nullptr;
    const char *end = nullptr;
    o->get_properties(element, "shvc-layer", &shvc, "dolby-vision-layer", &dv, end);
    const bool match_shvc = shvc && !std::strcmp(shvc, "el");
    const bool match_dv = dv && !std::strcmp(dv, "bl");
    std::printf("[fel-shvc] decoder=%s phase=%s shvc-layer=%.24s dolby-vision-layer=%.24s\n",
                type, phase, shvc ? shvc : "(unset)", dv ? dv : "(unset)");
    std::fflush(stdout);
    o->gfree(shvc);
    o->gfree(dv);
    if (apply) {
      if (!match_dv) o->set_properties(element, "dolby-vision-layer", "bl", end);
      if (!match_shvc) o->set_properties(element, "shvc-layer", "el", end);
    }
    return match_shvc && match_dv;
  }

  static int observe(GSignalInvocationHint *, unsigned count, const GValue *args, void *data) {
    if (count != 3) return 1;
    auto *observation = static_cast<Observation *>(data);
    // GstBin propagates this signal to all its parents. Count the direct addition.
    if (observation->get_object(args) != observation->get_object(args + 1)) return 1;
    void *element = observation->get_object(args + 2);
    if (!element) return 1;
    void *object_class = nullptr;
    std::memcpy(&object_class, element, sizeof object_class);
    if (!object_class) return 1;
    const void *shvc = observation->find_property(object_class, "shvc-layer");
    const void *dolby = shvc ? observation->find_property(object_class, "dolby-vision-layer") : nullptr;
    const char *name = (shvc || observation->output) ? observation->type_name(element) : nullptr;
    const bool decoder = name && !std::strcmp(name, "GstLXVideoDec");
    const bool dolby_bin = name && !std::strcmp(name, "GstDVBin");
    bool configured = false;
    if (observation->configure && (decoder || dolby_bin)) {
      if (writable_string(shvc, observation->string_type) && writable_string(dolby, observation->string_type)) {
        layer_values(observation, element, name, "before-set", true);
        configured = layer_values(observation, element, name, "after-set");
      } else {
        std::printf("[fel-shvc] decoder=%s lacks writable string layer properties\n", name);
        std::fflush(stdout);
      }
    }
    std::lock_guard<std::mutex> lock(observation->lock);
    ++observation->elements;
    if (shvc && (!observation->decoder[0] || (!observation->dv_layer && dolby))) {
      std::snprintf(observation->decoder, sizeof observation->decoder, "%s", name ? name : "unknown type");
      observation->dv_layer = dolby != nullptr;
    }
    if (observation->relay) {
      if (name && !std::strcmp(name, "GstH265Parse") && !observation->parser)
        observation->parser = observation->ref(element);
      if (dolby_bin && configured && !observation->dv_bin)
        observation->dv_bin = observation->ref(element);
    }
    if (decoder && configured && !observation->video_decoder) {
      observation->video_decoder = observation->ref(element);
      // The passive tracer must observe the buffers after the B rewrite.
      if (observation->whole_au && !observation->relay) observation->whole_au->attach(element);
      if (observation->sink) observation->sink->attach(element);
    }
    if (decoder && observation->output) observation->output->watch_decoder(element);
    return 1;
  }

  static void release(void *data) {
    auto *o = static_cast<Observation *>(data);
    if (o->video_decoder) o->unref(o->video_decoder);
    if (o->parser) o->unref(o->parser);
    if (o->dv_bin) o->unref(o->dv_bin);
    delete o;
  }

  static bool pin_callback_code() {
    // An emission already in flight can release the hook after adapter teardown.
    Dl_info info;
    if (!dladdr(reinterpret_cast<const void *>(&observe), &info)) return false;
    void *self = dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD | RTLD_NODELETE);
    if (!self) return false;
    dlclose(self);
    return true;
  }

public:
  FelDecoderProbe() = default;
  FelDecoderProbe(const FelDecoderProbe &) = delete;
  FelDecoderProbe &operator=(const FelDecoderProbe &) = delete;
  ~FelDecoderProbe() { stop(); }

  void start(bool early, bool configure = false, unsigned trace_id = 0, bool reassemble = false,
             bool inspect_output = false, bool parser_relay = false) {
    if (hook || unavailable) return;
    if (!gst) {
      const int flags = RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE;
      // Explicit FEL tests can initialize GStreamer before Load. Ordinary
      // playback stays on its usual path.
      gst = dlopen("libgstreamer-1.0.so.0", flags | (early && (configure || inspect_output) ? 0 : RTLD_NOLOAD));
    }
    if (!gst) return;

    int (*initialized)();
    if (!lookup(initialized, "gst_is_initialized")) {
      unavailable = true;
      status = "GStreamer probe APIs unavailable";
      return;
    }
    if (!initialized()) {
      if (!early || !(configure || inspect_output)) return;
      int (*init_check)(int *, char ***, void **);
      if (!lookup(init_check, "gst_init_check") || !init_check(nullptr, nullptr, nullptr)) {
        status = "GStreamer cold initialization failed";
        unavailable = true;
        return;
      }
      std::printf("[fel-shvc] GStreamer initialized before Starfish Load\n");
      std::fflush(stdout);
    }

    unavailable = true;
    status = "GStreamer probe APIs unavailable";
    auto *observation = new (std::nothrow) Observation;
    if (!observation) return;
    observation->configure = configure;
    if (inspect_output) {
      try { output = std::make_shared<FelOutputProbe>(); }
      catch (const std::bad_alloc &) { /* The output measurement is optional. */ }
      if (output && !output->init(gst)) output.reset();
      observation->output = output;
    }
    if (configure) {
      GType (*type_from_name)(const char *);
      if (!(lookup(type_from_name, "g_type_from_name") &&
            lookup(observation->set_properties, "g_object_set") &&
            lookup(observation->get_properties, "g_object_get") &&
            lookup(observation->ref, "g_object_ref") &&
            lookup(observation->unref, "g_object_unref") &&
            lookup(observation->gfree, "g_free"))) {
        delete observation;
        return;
      }
      observation->string_type = type_from_name("gchararray");
      if (reassemble || parser_relay) {
        try { whole_au = std::make_shared<FelAuBridge>(); }
        catch (const std::bad_alloc &) { /* Report the unavailable experiment below. */ }
        if (!whole_au || !whole_au->init(gst, parser_relay ? "C" : "B")) {
          whole_au.reset();
          status = "whole-AU GStreamer APIs unavailable";
          delete observation;
          return;
        }
        observation->whole_au = whole_au;
      }
      if (parser_relay) {
        try { relay = std::make_shared<FelParserRelay>(); }
        catch (const std::bad_alloc &) { /* The load reports the unavailable relay. */ }
        if (!relay || !relay->init(gst)) {
          relay.reset();
          status = "parser-relay GStreamer APIs unavailable";
          delete observation;
          return;
        }
        observation->relay = relay;
      }
      if (trace_id) {
        try { sink = std::make_shared<FelSinkTrace>(); }
        catch (const std::bad_alloc &) { /* Setup still works without trace storage. */ }
        if (sink) {
          sink->init(trace_id, gst);
          observation->sink = sink;
        }
      }
    }
    GType (*bin_type)();
    void *(*class_ref)(GType);
    void (*class_unref)(void *);
    unsigned (*signal_lookup)(const char *, GType);
    unsigned long (*add_hook)(unsigned, unsigned, EmissionHook, void *, void (*)(void *));
    if (lookup(bin_type, "gst_bin_get_type") && lookup(class_ref, "g_type_class_ref") &&
        lookup(class_unref, "g_type_class_unref") && lookup(signal_lookup, "g_signal_lookup") &&
        lookup(add_hook, "g_signal_add_emission_hook") && lookup(remove_hook, "g_signal_remove_emission_hook") &&
        lookup(observation->get_object, "g_value_get_object") &&
        lookup(observation->find_property, "g_object_class_find_property") &&
        lookup(observation->type_name, "g_type_name_from_instance") && pin_callback_code()) {
      const GType type = bin_type();
      void *bin_class = class_ref(type);
      if (bin_class) {
        signal = signal_lookup("deep-element-added", type);
        if (signal) hook = add_hook(signal, 0, observe, observation, release);
        class_unref(bin_class);
      }
    }
    if (hook) {
      std::lock_guard<std::mutex> lock(lifetime);
      result = observation;
      before_load = early;
      unavailable = false;
    } else {
      delete observation;
    }
  }

  FelAuBridge *au_bridge() const { return whole_au.get(); }
  const char *relay_error() const { return relay ? relay->error() : "parser relay unavailable"; }

  const char *arm_parser() {
    // The worker still owns the startup hook. No video has been fed yet.
    if (!result || !relay) return "parser relay unavailable";
    std::lock_guard<std::mutex> lock(result->lock);
    if (!result->parser) return "GstH265Parse was not found";
    if (!result->dv_bin) return "configured GstDVBin was not found";
    return relay->arm(result->parser, result->dv_bin, *whole_au) ? nullptr :
           "GstH265Parse:sink is not linked or its src does not lead directly to GstDVBin";
  }
  FelOutputStats output_samples() const { return output ? output->samples() : FelOutputStats{}; }
  void log_output_timestamps(unsigned id, const char *mode, bool finish = false) const {
    if (output) output->log_timestamps(id, mode, finish);
  }

  FelSinkStats sink_samples() const {
    return sink ? sink->samples() : FelSinkStats("unavailable", true);
  }

  bool rearm_sink(unsigned id) { return sink && sink->rearm(id); }
  void set_sink_anchor(FelTraceDigest layer0) { if (sink) sink->set_anchor(layer0); }

  bool decoder_configured() const {
    std::lock_guard<std::mutex> life(lifetime);
    if (!result) return false;
    std::lock_guard<std::mutex> lock(result->lock);
    return result->video_decoder != nullptr;
  }

  // Called on the adapter worker while it still owns the installed observer.
  bool decoder_values_match(const char *phase) const {
    if (!result) return false;
    void *element;
    {
      std::lock_guard<std::mutex> lock(result->lock);
      element = result->video_decoder;
    }
    return element && layer_values(result, element, "GstLXVideoDec", phase);
  }

  const char *watching() const {
    if (!result) return nullptr;
    return before_load ? "SHVC probe: watching before Load" : "SHVC probe: watching after Load";
  }

  void describe(char *out, size_t size) const {
    if (!result) {
      std::snprintf(out, size, "SHVC probe: %s", status);
      return;
    }
    std::lock_guard<std::mutex> lock(result->lock);
    if (result->decoder[0]) {
      std::snprintf(out, size, "shvc-layer visible: %s | DV layer: %s",
                    result->decoder, result->dv_layer ? "yes" : "no");
    } else {
      std::snprintf(out, size, "shvc-layer unseen | Gst elements: %u (%s Load)",
                    result->elements, before_load ? "before" : "after");
    }
  }

  void stop_observing() {
    {
      std::lock_guard<std::mutex> life(lifetime);
      result = nullptr;
    }
    if (hook) remove_hook(signal, hook);
    hook = 0;
  }

  void stop() {
    stop_observing();
    sink.reset();
    relay.reset();
    whole_au.reset();
    output.reset();
    if (gst) dlclose(gst);
    gst = nullptr;
  }
};

#endif
