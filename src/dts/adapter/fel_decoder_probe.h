#ifndef NV_FEL_DECODER_PROBE_H
#define NV_FEL_DECODER_PROBE_H

#include <dlfcn.h>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <new>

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

  struct Observation {
    void *(*get_object)(const GValue *) = nullptr;
    void *(*find_property)(void *, const char *) = nullptr;
    const char *(*type_name)(void *) = nullptr;
    std::mutex lock;
    unsigned elements = 0;
    bool dv_layer = false;
    char decoder[64] = "";
  };

  void *gst = nullptr;
  unsigned signal = 0;
  unsigned long hook = 0;
  void (*remove_hook)(unsigned, unsigned long) = nullptr;
  Observation *result = nullptr;  // Owned by the signal hook.
  const char *status = "GStreamer not initialized in app";
  bool unavailable = false, before_load = false;

  template<typename T>
  bool lookup(T &out, const char *name) {
    out = reinterpret_cast<T>(dlsym(gst, name));
    return out != nullptr;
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
    const bool shvc = observation->find_property(object_class, "shvc-layer") != nullptr;
    const bool dolby = shvc && observation->find_property(object_class, "dolby-vision-layer");
    std::lock_guard<std::mutex> lock(observation->lock);
    ++observation->elements;
    if (shvc && (!observation->decoder[0] || (!observation->dv_layer && dolby))) {
      const char *name = observation->type_name(element);
      std::snprintf(observation->decoder, sizeof observation->decoder, "%s", name ? name : "unknown type");
      observation->dv_layer = dolby;
    }
    return 1;
  }

  static void release(void *data) { delete static_cast<Observation *>(data); }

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

  void start(bool early) {
    if (hook || unavailable) return;
    if (!gst) gst = dlopen("libgstreamer-1.0.so.0", RTLD_NOW | RTLD_LOCAL | RTLD_NOLOAD | RTLD_NODELETE);
    if (!gst) return;

    int (*initialized)();
    if (!lookup(initialized, "gst_is_initialized")) {
      unavailable = true;
      status = "GStreamer probe APIs unavailable";
      return;
    }
    if (!initialized()) return;

    unavailable = true;
    status = "GStreamer probe APIs unavailable";
    auto *observation = new (std::nothrow) Observation;
    if (!observation) return;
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
      result = observation;
      before_load = early;
      unavailable = false;
    } else {
      delete observation;
    }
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

  void stop() {
    if (hook) remove_hook(signal, hook);
    hook = 0;
    result = nullptr;
    if (gst) dlclose(gst);
    gst = nullptr;
  }
};

#endif
