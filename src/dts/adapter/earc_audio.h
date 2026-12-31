#ifndef NV_EARC_AUDIO_H
#define NV_EARC_AUDIO_H

#include "../dts_media.h"
#include "fel_gst_abi.h"
extern "C" {
#include "../../js.h"
}
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <vector>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <sound/asound.h>
#include <sys/ioctl.h>
#include <unistd.h>

/* LG audio routing and clock integration adapted from Redgrave961's
 * AudioBypassWebOS in Kodi PR #30556, commit fcb9eae8.
 * Copyright (C) 2026 Team Kodi. SPDX-License-Identifier: GPL-2.0-or-later.
 * https://github.com/xbmc/xbmc/pull/30556
 */
class EarcAudio {
  static constexpr int mixer_port = 4;
  static constexpr int state_null = 1, state_paused = 3, state_playing = 4;
  static constexpr unsigned gst_format_time = 3;
  static constexpr size_t queue_limit = 2 * 1024 * 1024;
  struct Value {
    size_t type;
    union { uint64_t bits; void *pointer; } data[2];
  };
  using Hook = int (*)(void *, unsigned, const Value *, void *);
  using Probe = int (*)(void *, void *, void *);

  struct Api {
    void *gst = nullptr, *helpers = nullptr;
    int (*init)(int *, char ***, void **) = nullptr;
    void *(*make)(const char *, const char *) = nullptr;
    void *(*property)(void *, const char *) = nullptr;
    void *(*parse)(const char *, void **) = nullptr;
    void *(*bin_get)(void *, const char *) = nullptr;
    void *(*pad)(void *, const char *) = nullptr;
    void *(*ref)(void *) = nullptr;
    void (*unref)(void *) = nullptr;
    void (*mini_unref)(void *) = nullptr;
    void *(*parent)(void *) = nullptr;
    size_t (*pipeline_type)() = nullptr;
    int (*is_a)(void *, size_t) = nullptr;
    int (*set_state)(void *, int) = nullptr;
    int (*get_state)(void *, int *, int *, uint64_t) = nullptr;
    void *(*clock)(void *) = nullptr;
    uint64_t (*base_time)(void *) = nullptr;
    void (*start_time)(void *, uint64_t) = nullptr;
    void (*set_base_time)(void *, uint64_t) = nullptr;
    void (*use_clock)(void *, void *) = nullptr;
    void *(*sticky)(void *, unsigned, unsigned) = nullptr;
    void (*parse_segment)(void *, const void **) = nullptr;
    uint64_t (*running_time)(const void *, int, uint64_t) = nullptr;
    void *(*make_buffer)(void *, size_t, void *) = nullptr;
    size_t (*fill_buffer)(void *, size_t, const void *, size_t) = nullptr;
    size_t (*clear_buffer)(void *, size_t, unsigned char, size_t) = nullptr;
    size_t (*buffer_size)(void *) = nullptr;
    void *(*make_writable)(void *) = nullptr;
    unsigned long (*add_probe)(void *, unsigned, Probe, void *, void (*)(void *)) = nullptr;
    void (*emit)(void *, const char *, ...) = nullptr;
    void (*get)(void *, const char *, ...) = nullptr;
    void (*set)(void *, const char *, ...) = nullptr;
    size_t (*bin_type)() = nullptr;
    void *(*class_ref)(size_t) = nullptr;
    void (*class_unref)(void *) = nullptr;
    unsigned (*signal)(const char *, size_t) = nullptr;
    unsigned long (*add_hook)(unsigned, unsigned, Hook, void *, void (*)(void *)) = nullptr;
    void (*remove_hook)(unsigned, unsigned long) = nullptr;
    void *(*get_object)(const Value *) = nullptr;
    const char *(*type_name)(void *) = nullptr;
    struct LunaContext {
      int (*cb)(void *, void *, void *);
      void *userdata, *reserved;
      int multiple, public_bus;
      unsigned long token;
    };
    int (*luna)(const char *, const char *, LunaContext *) = nullptr;

    template<typename T>
    bool load(T &fn, const char *name) {
      fn = reinterpret_cast<T>(dlsym(gst, name));
      return fn != nullptr;
    }

    bool open() {
      gst = dlopen("libgstreamer-1.0.so.0", RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
      helpers = dlopen("libhelpers.so.2", RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
      if (!gst || !helpers) return false;
      luna = reinterpret_cast<decltype(luna)>(dlsym(helpers, "HLunaServiceCall"));
      return luna && load(init, "gst_init_check") && init(nullptr, nullptr, nullptr) &&
        load(make, "gst_element_factory_make") && load(property, "g_object_class_find_property") &&
        load(parse, "gst_parse_launch") && load(bin_get, "gst_bin_get_by_name") &&
        load(pad, "gst_element_get_static_pad") && load(ref, "gst_object_ref") &&
        load(unref, "gst_object_unref") && load(mini_unref, "gst_mini_object_unref") &&
        load(parent, "gst_object_get_parent") && load(pipeline_type, "gst_pipeline_get_type") &&
        load(is_a, "g_type_check_instance_is_a") && load(set_state, "gst_element_set_state") &&
        load(get_state, "gst_element_get_state") && load(clock, "gst_element_get_clock") &&
        load(base_time, "gst_element_get_base_time") && load(start_time, "gst_element_set_start_time") &&
        load(set_base_time, "gst_element_set_base_time") && load(use_clock, "gst_pipeline_use_clock") &&
        load(sticky, "gst_pad_get_sticky_event") && load(parse_segment, "gst_event_parse_segment") &&
        load(running_time, "gst_segment_to_running_time") && load(make_buffer, "gst_buffer_new_allocate") &&
        load(fill_buffer, "gst_buffer_fill") && load(clear_buffer, "gst_buffer_memset") &&
        load(buffer_size, "gst_buffer_get_size") && load(make_writable, "gst_mini_object_make_writable") &&
        load(add_probe, "gst_pad_add_probe") && load(emit, "g_signal_emit_by_name") &&
        load(get, "g_object_get") && load(set, "g_object_set") &&
        load(bin_type, "gst_bin_get_type") && load(class_ref, "g_type_class_ref") &&
        load(class_unref, "g_type_class_unref") && load(signal, "g_signal_lookup") &&
        load(add_hook, "g_signal_add_emission_hook") && load(remove_hook, "g_signal_remove_emission_hook") &&
        load(get_object, "g_value_get_object") && load(type_name, "g_type_name_from_instance");
    }

    ~Api() {
      if (helpers) dlclose(helpers);
      if (gst) dlclose(gst);
    }
  };

  struct Observation {
    std::shared_ptr<Api> api;
    std::mutex lock;
    void *element = nullptr, *pad = nullptr;
    ~Observation() {
      if (pad) api->unref(pad);
      if (element) api->unref(element);
    }
  };
  struct Burst {
    std::vector<uint8_t> data;
    uint64_t pts, duration;
  };

  std::shared_ptr<Api> api;
  std::shared_ptr<Observation> observation;
  unsigned signal = 0;
  unsigned long hook = 0;
  int control = -1, ipc = -1, codec = 0, rate = 0;
  void *pipeline = nullptr, *source = nullptr, *sink = nullptr;
  std::deque<Burst> queue;
  size_t bytes = 0;
  std::vector<unsigned> previous_converters;
  std::string media_info, disconnect_payload, unregister_payload;
  std::atomic<unsigned> sink_buffers{0};
  std::atomic<bool> sink_error{false};
  bool atmos = false, primed = false, synced = false, reported = false, end_requested = false, end_sent = false;
  void *video_root = nullptr;
  uint64_t last_base = UINT64_MAX;
  std::chrono::steady_clock::time_point deadline;

  static std::vector<unsigned> converters(const char *phase) {
    std::vector<unsigned> result;
    DIR *dir = opendir("/proc/aaudio/instances");
    if (!dir) {
      std::printf("[earc-diag] converter list unavailable errno=%d\n", errno);
      std::fflush(stdout);
      return result;
    }
    while (dirent *entry = readdir(dir)) {
      char path[128], target[256];
      int len = std::snprintf(path, sizeof path, "/proc/aaudio/instances/%s", entry->d_name);
      if (len <= 0 || size_t(len) >= sizeof path) continue;
      const ssize_t size = readlink(path, target, sizeof target - 1);
      if (size <= 0) continue;
      target[size] = 0;
      if (!std::strstr(target, "/srcbin/") && !std::strstr(target, "/srcbin")) continue;
      char *end = nullptr;
      const unsigned long uid = std::strtoul(entry->d_name, &end, 16);
      if (end != entry->d_name && !*end && uid && uid <= UINT32_MAX) {
        result.push_back(unsigned(uid));
        std::printf("[earc-diag] converter phase=%s id=%08x path=%s\n", phase, unsigned(uid), target);
      }
    }
    closedir(dir);
    return result;
  }

  static bool lg_g3() {
    std::FILE *file = std::fopen("/var/run/nyx/device_info.json", "rb");
    if (!file) return false;
    char json[4096];
    const size_t size = std::fread(json, 1, sizeof json - 1, file);
    std::fclose(file);
    json[size] = '\0';
    char model[64]{};
    if (!js_texto(json, nullptr, "product_id", model, sizeof model))
      js_texto(json, nullptr, "device_name", model, sizeof model);
    return !std::strncmp(model, "OLED", 4) && std::strspn(model + 4, "0123456789") == 2 &&
           !std::strncmp(model + 6, "G3", 2);
  }

  bool converter_format() {
    struct Request { int32_t timeout; uint32_t length; uint64_t address; };
    struct Format { uint32_t command, id, sender, action, option, target, event, length, values[8]; };
    const auto current = converters("first-buffer");
    unsigned fresh = 0;
    size_t new_count = 0;
    for (unsigned uid : current) {
      if (std::find(previous_converters.begin(), previous_converters.end(), uid) != previous_converters.end()) continue;
      ++new_count;
      fresh = std::max(fresh, uid);
    }
    std::printf("[earc-diag] converters before=%zu current=%zu new=%zu\n",
                previous_converters.size(), current.size(), new_count);
    // Kodi picks the last new UID from a sorted set. Try that rule for the
    // two converters seen when starting TrueHD on the LG G3.
    const bool g3_dual = new_count == 2 && codec == DTS_EARC_TRUEHD && lg_g3();
    if (new_count != 1 && !g3_dual) {
      std::printf("[earc-diag] converter configuration skipped: no unique converter\n");
      std::fflush(stdout);
      return false;
    }
    std::printf("[earc-diag] selected converter id=%08x mixer=%d method=%s\n",
                fresh, mixer_port, g3_dual ? "g3-highest-new-id" : "single-new-id");
    const unsigned hz = rate;
    const Format format{0x50020020, 0, 0, 1, 0, fresh, 0, 32, {hz, 8, 16, 0, 0, hz, 8, 16}};
    Request req{0, 32, reinterpret_cast<uintptr_t>(&format)};
    const int result = ioctl(ipc, _IOW('M', 2, Request), &req);
    const int error = result < 0 ? errno : 0;
    std::printf("[earc-diag] converter configuration id=%08x result=%d errno=%d rate=%u channels=8 bits=16\n",
                fresh, result, error, hz);
    std::fflush(stdout);
    return result == 0;
  }

  bool output_type(snd_ctl_elem_value &value, bool write = false) const {
    value.id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
    std::strncpy(reinterpret_cast<char *>(value.id.name), "Sndout EARC Outputtype", sizeof value.id.name - 1);
    return ioctl(control, write ? SNDRV_CTL_IOCTL_ELEM_WRITE : SNDRV_CTL_IOCTL_ELEM_READ, &value) >= 0;
  }

  bool output_is_bitstream() const {
    snd_ctl_elem_value value{};
    return output_type(value) && value.value.integer.value[4] != 1;
  }

  void mix_output() const {
    snd_ctl_elem_value value{};
    if (!output_type(value)) return;
    value.value.integer.value[1] = 1;
    value.value.integer.value[2] = 0;
    value.value.integer.value[3] = 0;
    value.value.integer.value[4] = 1;
    output_type(value, true);
  }

  enum class AudioCall { Register, Describe, Connect, Resync, Disconnect, Unregister };

  static const char *audio_method(AudioCall method) {
    static const char *const labels[] = {
      "UMI/register", "tv/setQualityAttribute:input", "UMI/connect",
      "tv/setQualityAttribute:resync", "UMI/disconnect", "UMI/unregister",
    };
    return labels[static_cast<unsigned>(method)];
  }

  template<AudioCall method>
  static int luna_reply(void *, void *message, void *) {
    using PayloadReader = const char *(*)(void *);
    static const auto read = []() -> PayloadReader {
      const int flags = RTLD_LAZY | RTLD_LOCAL | RTLD_NODELETE;
      void *ls = dlopen("libluna-service2.so.3", flags);
      if (!ls) ls = dlopen("libluna-service2.so", flags);
      if (!ls) return nullptr;
      const auto reader = reinterpret_cast<PayloadReader>(dlsym(ls, "LSMessageGetPayload"));
      dlclose(ls);
      return reader;
    }();

    const char *json = read && message ? read(message) : nullptr;
    char value[8]{};
    const bool has_result = json && js_bruto(json, nullptr, "returnValue", value, sizeof value) &&
      (!std::strcmp(value, "true") || !std::strcmp(value, "false"));
    const bool has_error = json && js_tem(json, nullptr, "errorCode");
    std::printf("[earc-diag] LG audio reply method=%s payload=%d returnValue=%s hasErrorCode=%d errorCode=%.0f\n",
                audio_method(method), !!json, has_result ? value : "missing", has_error,
                has_error ? js_num(json, nullptr, "errorCode", -1.0) : 0.0);
    std::fflush(stdout);
    return 1;
  }

  void send(AudioCall method, const char *payload) const {
    // Reply contexts outlive the audio session. The callback never refers to EarcAudio.
    static struct {
      const char *uri;
      Api::LunaContext context;
    } requests[] = {
      {"luna://com.webos.service.audio/UMI/register",
       {luna_reply<AudioCall::Register>, nullptr, nullptr, 0, 1, 0}},
      {"luna://com.webos.service.audio/tv/setQualityAttribute",
       {luna_reply<AudioCall::Describe>, nullptr, nullptr, 0, 1, 0}},
      {"luna://com.webos.service.audio/UMI/connect",
       {luna_reply<AudioCall::Connect>, nullptr, nullptr, 0, 1, 0}},
      {"luna://com.webos.service.audio/tv/setQualityAttribute",
       {luna_reply<AudioCall::Resync>, nullptr, nullptr, 0, 1, 0}},
      {"luna://com.webos.service.audio/UMI/disconnect",
       {luna_reply<AudioCall::Disconnect>, nullptr, nullptr, 0, 1, 0}},
      {"luna://com.webos.service.audio/UMI/unregister",
       {luna_reply<AudioCall::Unregister>, nullptr, nullptr, 0, 1, 0}},
    };
    // This also runs during teardown on adapters with an older C++ runtime.
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    auto &request = requests[static_cast<unsigned>(method)];
    const int lock_error = pthread_mutex_lock(&lock);
    if (lock_error) {
      std::printf("[earc-diag] LG audio call skipped method=%s lock_error=%d\n",
                  audio_method(method), lock_error);
      std::fflush(stdout);
      return;
    }
    const int result = api->luna(request.uri, payload, &request.context);
    pthread_mutex_unlock(&lock);
    std::printf("[earc-diag] LG audio call method=%s helper_result=%d\n", audio_method(method), result);
    std::fflush(stdout);
  }

  void call(AudioCall method, const std::string &contents) const {
    const std::string payload = "{" + contents + "}";
    send(method, payload.c_str());
  }

  static const char *mixer() {
    return R"("source":"AMIXER","sourcePort":4,"sink":"MAIN")";
  }

  static const char *attribute() {
    return R"("pipelineAttribute":{"sourceType":"MEDIA","sourceAttribute":"MEDIA","playFormatType":"media"})";
  }

  void report(bool configure) const {
    std::string contents = R"("categoryType":"audioInputInfo","requestType":"setAudioInputInfo","pipelineInfo":{)" + media_info;
    if (configure) contents += R"(,"resource":"AMIXER4","sourceType":"MEDIA","sourceAttribute":"MEDIA","contentType":"movie","pipelinetype":"audiovideo")";
    contents += R"(},"categoryInfo":{)";
    if (configure) contents += std::string(R"("codec":")") +
      (codec == DTS_EARC_TRUEHD ? "truehd" : "pcm") + R"(","channel":"8","immersive":")" + (atmos ? "atmos" : "none") + "\"";
    call(configure ? AudioCall::Describe : AudioCall::Resync, contents + "}");
  }

  static int sink_probe(void *, void *info, void *ctx) {
    auto &a = *static_cast<EarcAudio *>(ctx);
    const unsigned index = a.sink_buffers.fetch_add(1, std::memory_order_relaxed);
    if (!index) {
      const auto *probe = static_cast<const fel_gst::ProbeInfo *>(info);
      const size_t size = probe && probe->data ? a.api->buffer_size(probe->data) : 0;
      std::printf("[earc-diag] first sink buffer codec=%d bytes=%zu carrier=%dHz atmos=%d\n",
                  a.codec, size, a.rate, a.atmos);
      std::fflush(stdout);
      a.api->set(a.sink, "pcm-multi-ch", 0, nullptr);
      if (!a.converter_format()) {
        a.sink_error.store(true, std::memory_order_release);
        return fel_gst::probe_drop;
      }
      a.call(AudioCall::Register, a.media_info);
      a.report(true);
      a.call(AudioCall::Connect, a.media_info + "," + mixer() + "," + attribute() + R"(,"activate":true)");
      // The first buffer was allocated as silence to negotiate the carrier.
      return fel_gst::probe_ok;
    }
    if (index == 1) a.api->set(a.sink, "pcm-multi-ch", 1, nullptr);
    if (a.output_is_bitstream()) return fel_gst::probe_ok;
    // Never let an IEC 61937 burst reach the TV mixer as audible PCM.
    auto *probe = static_cast<fel_gst::ProbeInfo *>(info);
    void *buffer = a.api->make_writable(probe->data);
    probe->data = buffer;
    if (!buffer) return fel_gst::probe_drop;
    a.api->clear_buffer(buffer, 0, 0, a.api->buffer_size(buffer));
    return fel_gst::probe_ok;
  }

  static int watch(void *, unsigned count, const Value *values, void *ctx) {
    auto a = *static_cast<std::shared_ptr<Observation> *>(ctx);
    if (count != 3 || a->api->get_object(values) != a->api->get_object(values + 1)) return 1;
    void *element = a->api->get_object(values + 2);
    if (!element) return 1;
    const char *name = a->api->type_name(element);
    if (!name || (std::strcmp(name, "GstLxVideoSink") && std::strcmp(name, "GstLXVideoSink"))) return 1;
    std::lock_guard<std::mutex> guard(a->lock);
    if (a->pad) return 1;
    a->pad = a->api->pad(element, "sink");
    if (a->pad) a->element = a->api->ref(element);
    return 1;
  }

  static void release_watch(void *ctx) {
    delete static_cast<std::shared_ptr<Observation> *>(ctx);
  }

  bool open_devices() {
    control = ::open("/dev/snd/controlC0", O_RDWR | O_CLOEXEC);
    ipc = ::open("/dev/lg/audio_uimc", O_RDWR | O_CLOEXEC);
    snd_ctl_elem_value value{};
    if (control < 0 || ipc < 0 || !output_type(value)) return false;
    void *element = api->make("audiosink", nullptr);
    if (!element) return false;
    void *klass = nullptr;
    std::memcpy(&klass, element, sizeof klass);
    const bool usable = klass && api->property(klass, "pcm-multi-ch") && api->property(klass, "pcm-bypass");
    api->unref(element);
    return usable;
  }

  bool build(const char *media_id) {
    if (!media_id || !*media_id || std::strpbrk(media_id, "\"\\\n\r")) return false;
    media_info = std::string(R"("pipelineId":")") + media_id + R"(","streamType":"umimedia")";
    // Build the shutdown messages before starting the pipeline. Formatting
    // them in the destructor pulled CXXABI_1.3.15 into the Starfish adapter.
    disconnect_payload = "{" + media_info + "," + mixer() + "}";
    unregister_payload = "{" + media_info + "," + attribute() + "}";
    char desc[440];
    std::snprintf(desc, sizeof desc,
      "appsrc name=source format=time block=false max-bytes=%d "
      "caps=\"audio/x-raw,format=S16LE,acmod=(uint)0,es=(boolean)true,codec-str=(string)mat,"
      "clock-x4=(boolean)%s,data-rate=(int)%d,data-channels=(int)8,data-bps=(int)16,"
      "layout=interleaved,rate=%d,channels=8,channel-mask=(bitmask)0xc3f\" ! "
      "audiosink name=sink mixer=true index=%d lipsync=true pcm-multi-ch=true",
      rate * 8, rate == 192000 ? "true" : "false", rate, rate, mixer_port);
    pipeline = api->parse(desc, nullptr);
    if (!pipeline) return false;
    source = api->bin_get(pipeline, "source");
    sink = api->bin_get(pipeline, "sink");
    if (!source || !sink) return false;
    void *pad = api->pad(sink, "sink");
    if (!pad) return false;
    const auto probe = api->add_probe(pad, fel_gst::buffer, sink_probe, this, nullptr);
    api->unref(pad);
    if (!probe) return false;
    mix_output();
    previous_converters = converters("before-start");
    return api->set_state(pipeline, state_paused) != 0;
  }

  bool push(uint64_t pts, size_t size, const Burst *burst) {
    void *buffer = api->make_buffer(nullptr, size, nullptr);
    if (!buffer) return false;
    const auto n = burst ? api->fill_buffer(buffer, 0, burst->data.data(), size) :
                           api->clear_buffer(buffer, 0, 0, size);
    if (n != size) { api->mini_unref(buffer); return false; }
    const uint64_t duration = burst ? burst->duration : 0;
    std::memcpy(static_cast<uint8_t *>(buffer) + offsetof(fel_gst::BufferHead, pts), &pts, sizeof pts);
    std::memcpy(static_cast<uint8_t *>(buffer) + offsetof(fel_gst::BufferHead, duration), &duration, sizeof duration);
    int status = -1;
    api->emit(source, "push-buffer", buffer, &status);
    api->mini_unref(buffer);
    return status == fel_gst::flow_ok;
  }

public:
  static bool supported() {
    try {
      EarcAudio audio;
      audio.api = std::make_shared<Api>();
      return audio.api->open() && audio.open_devices();
    } catch (const std::bad_alloc &) { return false; }
  }

  bool open(int format, bool immersive, int sample_rate) {
    try {
      api = std::make_shared<Api>();
      if (!api->open() || !open_devices()) return false;
      codec = format;
      atmos = immersive;
      rate = codec == DTS_EARC_TRUEHD && sample_rate % 44100 == 0 ? 176400 : 192000;
      observation = std::make_shared<Observation>();
      observation->api = api;
      Dl_info self{};
      if (!dladdr(reinterpret_cast<const void *>(&watch), &self)) return false;
      void *module = dlopen(self.dli_fname, RTLD_NOW | RTLD_NOLOAD | RTLD_NODELETE);
      if (!module) return false;
      dlclose(module);
      const size_t type = api->bin_type();
      void *klass = api->class_ref(type);
      if (!klass) return false;
      signal = api->signal("deep-element-added", type);
      api->class_unref(klass);
      if (!signal) return false;
      auto *ctx = new std::shared_ptr<Observation>(observation);
      hook = api->add_hook(signal, 0, watch, ctx, release_watch);
      if (!hook) delete ctx;
      return hook != 0;
    } catch (const std::bad_alloc &) { return false; }
  }

  /* Match the adapter Feed result: queued, temporarily full, or failed. */
  int enqueue(const DtsFrame &f) {
    if (end_requested || f.pts_ns < 0 || f.duration_ns < 0 || f.size > queue_limit) return -1;
    if (f.size > queue_limit - bytes) return 0;
    try {
      queue.push_back({std::vector<uint8_t>(f.data, f.data + f.size), uint64_t(f.pts_ns), uint64_t(f.duration_ns)});
    } catch (const std::bad_alloc &) { return -1; }
    bytes += f.size;
    return 1;
  }

  void eos() { end_requested = true; }

  void pause() {
    deadline = {};
    if (pipeline && synced) api->set_state(pipeline, state_paused);
    synced = false;
  }

  bool tick(const char *media_id, bool playing, bool first_frame) {
    if (sink_error.load(std::memory_order_acquire)) return startup_failed("first sink buffer");
    if (!playing) return true;
    if (queue.empty()) {
      if (end_requested && source && !end_sent) {
        int result = -1;
        api->emit(source, "end-of-stream", &result);
        end_sent = result == fel_gst::flow_ok;
      }
      return !synced || end_requested || output_is_bitstream();
    }
    const auto now = std::chrono::steady_clock::now();
    if (deadline.time_since_epoch().count() == 0) deadline = now + std::chrono::seconds(4);
    void *pad;
    {
      std::lock_guard<std::mutex> lock(observation->lock);
      pad = observation->pad;
      if (pad && !video_root) {
        void *node = api->ref(observation->element);
        while (node && !api->is_a(node, api->pipeline_type())) {
          void *parent = api->parent(node);
          api->unref(node);
          node = parent;
        }
        video_root = node;
      }
    }
    if (!pad || !video_root || !media_id || !*media_id)
      return now < deadline || startup_failed("video sink, pipeline or media ID timeout");
    void *event = api->sticky(pad, fel_gst::segment, 0);
    if (!event) return now < deadline || startup_failed("video segment timeout");
    const void *seg = nullptr;
    api->parse_segment(event, &seg);
    const bool ok = seg ? pump(seg, video_root, media_id, first_frame, now) : startup_failed("invalid video segment");
    api->mini_unref(event);
    return ok;
  }

  ~EarcAudio() {
    if (hook) api->remove_hook(signal, hook);
    if (pipeline) {
      api->set_state(pipeline, state_null);
      if (sink_buffers && !media_info.empty()) {
        send(AudioCall::Disconnect, disconnect_payload.c_str());
        send(AudioCall::Unregister, unregister_payload.c_str());
        mix_output();
      }
      if (source) api->unref(source);
      if (sink) api->unref(sink);
      api->unref(pipeline);
    }
    if (video_root) api->unref(video_root);
    if (control >= 0) close(control);
    if (ipc >= 0) close(ipc);
  }

private:
  static bool startup_failed(const char *stage) {
    std::printf("[earc-diag] output failed stage=%s\n", stage);
    std::fflush(stdout);
    return false;
  }

  bool pump(const void *seg, void *root, const char *media_id, bool first_frame,
            std::chrono::steady_clock::time_point now) {
    if (!pipeline && !build(media_id)) return startup_failed("audio pipeline setup");
    if (!primed) {
      // Negotiate the sink with a silent carrier packet. Keep the first
      // genuine burst until LG has switched the output out of PCM mix.
      const uint64_t time = api->running_time(seg, gst_format_time, queue.front().pts);
      std::printf("[earc-diag] sending first carrier buffer bytes=%zu queued=%zu\n",
                  queue.front().data.size(), bytes);
      std::fflush(stdout);
      if (!push(time == UINT64_MAX ? 0 : time, queue.front().data.size(), nullptr))
        return startup_failed("first carrier buffer push");
      primed = true;
    }
    if (!output_is_bitstream()) {
      if (synced) return startup_failed("bitstream output lost");
      return now < deadline || startup_failed("bitstream output timeout");
    }
    int current = state_null;
    api->get_state(root, &current, nullptr, 0);
    if (current != state_playing) return now < deadline || startup_failed("video playing timeout");
    const uint64_t base = api->base_time(root);
    if (!synced || base != last_base) {
      void *clock = api->clock(root);
      if (!clock) return now < deadline || startup_failed("video clock timeout");
      api->set_state(pipeline, state_paused);
      api->use_clock(pipeline, clock);
      api->unref(clock);
      api->start_time(pipeline, UINT64_MAX);
      api->set_base_time(pipeline, base);
      if (!api->set_state(pipeline, state_playing)) return startup_failed("audio pipeline Play");
      last_base = base;
      synced = true;
      std::printf("[earc] bitstream clock synchronized | codec=%d carrier=%dHz × 8\n", codec, rate);
      std::fflush(stdout);
    }
    if (first_frame && !reported) { report(false); reported = true; }
    uint64_t pending = 0;
    api->get(source, "current-level-bytes", &pending, nullptr);
    while (!queue.empty() && pending < unsigned(rate * 8)) {
      const auto &burst = queue.front();
      const uint64_t time = api->running_time(seg, gst_format_time, burst.pts);
      if (time != UINT64_MAX) {
        if (!push(time, burst.data.size(), &burst)) return startup_failed("bitstream buffer push");
        pending += burst.data.size();
      }
      bytes -= burst.data.size();
      queue.pop_front();
    }
    if (end_requested && queue.empty() && !end_sent) {
      int result = -1;
      api->emit(source, "end-of-stream", &result);
      end_sent = result == fel_gst::flow_ok;
    }
    return true;
  }
};

#endif
