#ifndef NV_FEL_AU_BRIDGE_H
#define NV_FEL_AU_BRIDGE_H

#include "fel_gst_abi.h"
#include <cstdio>
#include <cstring>
#include <deque>
#include <dlfcn.h>
#include <memory>
#include <mutex>
#include <new>
#include <vector>

/* Variant B keeps the Starfish pipeline, but uses the original complete AU
 * at the decoder sink after every byte of its Starfish fragments is matched.
 * PTS alone cannot match the fragments: several distinct AUs share a PTS. */
class FelAuBridge {
  using Probe = int (*)(void *, void *, void *);
  struct Api {
    void *(*get_pad)(void *, const char *);
    unsigned long (*add_probe)(void *, unsigned, Probe, void *, void (*)(void *));
    void (*remove_probe)(void *, unsigned long);
    void (*unref_pad)(void *);
    void (*unref_mini)(void *);
    int (*map)(void *, fel_gst::MapInfo *, int);
    void (*unmap)(void *, fel_gst::MapInfo *);
    void *(*allocate)(void *, size_t, void *);
    size_t (*fill)(void *, size_t, const void *, size_t);
    int (*set_flags)(void *, unsigned);
    unsigned (*get_flags)(void *);
    unsigned (*quark)(const char *);
    void *(*get_qdata)(void *, unsigned);
    void (*set_qdata)(void *, unsigned, void *, void (*)(void *));
    void *(*new_list)(unsigned);
    unsigned (*list_length)(void *);
    void *(*list_buffer)(void *, unsigned);
    void (*list_insert)(void *, int, void *);
  };
  struct Unit {
    uint64_t id, pts, duration;
    bool key;
    std::vector<uint8_t> bytes;
  };
  struct State {
    Api api{};
    std::mutex lock;
    std::deque<Unit> expected;
    size_t queued = 0, matched = 0;
    uint64_t next_id = 1, delivered = 0;
    unsigned fragments = 0, marker = 0;
    const char *failure = nullptr;
    bool closed = false;

    void fail(const char *why, size_t incoming = 0) {
      if (failure) return;
      failure = why;
      std::printf("[fel-au] B invalid: %s | next=%llu matched=%zu incoming=%zu queued=%zu\n",
                  why, (unsigned long long)(expected.empty() ? next_id : expected.front().id),
                  matched, incoming, queued);
      std::fflush(stdout);
    }
  };

  std::shared_ptr<State> state = std::make_shared<State>();
  void *pad = nullptr;
  unsigned long hook = 0;

  template<typename T>
  static bool lookup(void *gst, T &out, const char *name) {
    out = reinterpret_cast<T>(dlsym(gst, name));
    return out != nullptr;
  }

  static void write_clock(void *buffer, size_t offset, uint64_t time) {
    std::memcpy(static_cast<uint8_t *>(buffer) + offset, &time, sizeof time);
  }

  static void *match_buffer(State &s, void *input) {
    if (!input || s.expected.empty()) {
      s.fail("decoder received a buffer with no matching Feed AU");
      return nullptr;
    }
    const auto &unit = s.expected.front();
    fel_gst::MapInfo map{};
    if (!s.api.map(input, &map, fel_gst::map_read)) {
      s.fail("cannot map decoder fragment");
      return nullptr;
    }
    const size_t size = map.size;
    const bool match = size && size <= unit.bytes.size() - s.matched &&
                       !std::memcmp(unit.bytes.data() + s.matched, map.data, size);
    s.api.unmap(input, &map);
    if (!match) {
      s.fail("decoder fragment differs from the original Feed AU", size);
      return nullptr;
    }

    ++s.fragments;
    s.matched += size;
    if (s.matched < unit.bytes.size()) return nullptr;

    void *full = s.api.allocate(nullptr, unit.bytes.size(), nullptr);
    const unsigned flags = (s.delivered ? 0u : fel_gst::discont) | (unit.key ? 0u : fel_gst::delta_unit);
    if (!full || s.api.fill(full, 0, unit.bytes.data(), unit.bytes.size()) != unit.bytes.size() ||
        (flags && !s.api.set_flags(full, flags))) {
      if (full) s.api.unref_mini(full);
      s.fail("cannot construct the whole-AU decoder buffer");
      return nullptr;
    }
    write_clock(full, offsetof(fel_gst::BufferHead, pts), unit.pts);
    write_clock(full, offsetof(fel_gst::BufferHead, dts), UINT64_MAX);
    write_clock(full, offsetof(fel_gst::BufferHead, duration), unit.duration);
    // GstPad's default list chain can run buffer probes again for each member.
    s.api.set_qdata(full, s.marker, &s, nullptr);
    if (++s.delivered <= 8 || s.delivered % 240 == 0) {
      std::printf("[fel-au] B output=%llu fragments=%u bytes=%zu pts_ns=%llu duration_ns=%llu key=%d flags=0x%x\n",
                  (unsigned long long)s.delivered, s.fragments, unit.bytes.size(),
                  (unsigned long long)unit.pts, (unsigned long long)unit.duration,
                  int(unit.key), s.api.get_flags(full));
      std::fflush(stdout);
    }
    s.queued -= unit.bytes.size();
    s.expected.pop_front();
    s.matched = s.fragments = 0;
    return full;
  }

  static void replace(void *info, void *replacement) {
    std::memcpy(static_cast<uint8_t *>(info) + offsetof(fel_gst::ProbeInfo, data),
                &replacement, sizeof replacement);
  }

  static int rewrite(void *, void *info, void *data) {
    auto &s = **static_cast<std::shared_ptr<State> *>(data);
    std::lock_guard<std::mutex> lock(s.lock);
    if (s.closed || s.failure) return fel_gst::probe_drop;

    fel_gst::ProbeInfo head;
    std::memcpy(&head, info, sizeof head);
    if (head.type & fel_gst::buffer) {
      if (head.data && s.api.get_qdata(head.data, s.marker) == &s) return fel_gst::probe_ok;
      if (void *full = match_buffer(s, head.data)) {
        replace(info, full);
        s.api.unref_mini(head.data);
        return fel_gst::probe_ok;
      }
    } else if (head.data) {
      const auto count = s.api.list_length(head.data);
      void *accepted = s.api.new_list(count);
      if (!accepted) {
        s.fail("cannot construct a whole-AU decoder list");
        return fel_gst::probe_drop;
      }
      for (unsigned i = 0; i < count && !s.failure; ++i) {
        if (void *full = match_buffer(s, s.api.list_buffer(head.data, i)))
          s.api.list_insert(accepted, -1, full);
      }
      if (!s.failure && s.api.list_length(accepted)) {
        replace(info, accepted);
        s.api.unref_mini(head.data);
        return fel_gst::probe_ok;
      }
      s.api.unref_mini(accepted);
    }
    return fel_gst::probe_drop;
  }

  static void release(void *context) {
    delete static_cast<std::shared_ptr<State> *>(context);
  }

public:
  ~FelAuBridge() {
    if (!pad) return;
    {
      std::lock_guard<std::mutex> lock(state->lock);
      state->closed = true;
      std::printf("[fel-au] B end whole=%llu pending=%zu matched=%zu status=%s\n",
                  (unsigned long long)state->delivered, state->expected.size(), state->matched,
                  state->failure ? state->failure : "ok");
      std::fflush(stdout);
    }
    if (hook) state->api.remove_probe(pad, hook);
    state->api.unref_pad(pad);
  }

  bool init(void *gst) {
    auto &a = state->api;
    if (!(lookup(gst, a.get_pad, "gst_element_get_static_pad") &&
          lookup(gst, a.add_probe, "gst_pad_add_probe") && lookup(gst, a.remove_probe, "gst_pad_remove_probe") &&
          lookup(gst, a.unref_pad, "gst_object_unref") && lookup(gst, a.unref_mini, "gst_mini_object_unref") &&
          lookup(gst, a.map, "gst_buffer_map") && lookup(gst, a.unmap, "gst_buffer_unmap") &&
          lookup(gst, a.allocate, "gst_buffer_new_allocate") && lookup(gst, a.fill, "gst_buffer_fill") &&
          lookup(gst, a.set_flags, "gst_buffer_set_flags") && lookup(gst, a.get_flags, "gst_buffer_get_flags") &&
          lookup(gst, a.quark, "g_quark_from_string") && lookup(gst, a.get_qdata, "gst_mini_object_get_qdata") &&
          lookup(gst, a.set_qdata, "gst_mini_object_set_qdata") &&
          lookup(gst, a.new_list, "gst_buffer_list_new_sized") && lookup(gst, a.list_length, "gst_buffer_list_length") &&
          lookup(gst, a.list_buffer, "gst_buffer_list_get") && lookup(gst, a.list_insert, "gst_buffer_list_insert")))
      return false;
    state->marker = a.quark("nuvio-fel-whole-au");
    return state->marker != 0;
  }

  void attach(void *decoder) {
    auto &s = *state;
    std::lock_guard<std::mutex> lock(s.lock);
    pad = s.api.get_pad(decoder, "sink");
    if (!pad) { s.fail("decoder sink pad unavailable"); return; }
    auto *context = new (std::nothrow) std::shared_ptr<State>(state);
    if (!context) { s.fail("decoder bridge allocation failed"); return; }
    hook = s.api.add_probe(pad, fel_gst::buffer | fel_gst::buffer_list, rewrite, context, release);
    if (!hook) { s.fail("cannot install whole-AU decoder probe"); return; }
    std::printf("[fel-au] B whole-AU bridge installed at GstLXVideoDec:sink\n");
    std::fflush(stdout);
  }

  uint64_t enqueue(const uint8_t *data, size_t size, uint64_t pts, uint64_t duration, bool key) {
    auto &s = *state;
    std::lock_guard<std::mutex> lock(s.lock);
    if (s.failure) return 0;
    constexpr size_t budget = 32u * 1024u * 1024u;
    if (!data || !size || size > budget - s.queued || s.expected.size() >= 512) {
      s.fail("whole-AU queue limit exceeded or empty Feed AU");
      return 0;
    }
    try {
      s.expected.push_back(Unit{s.next_id, pts, duration, key, std::vector<uint8_t>(data, data + size)});
    } catch (const std::bad_alloc &) {
      s.fail("whole-AU queue allocation failed");
      return 0;
    }
    s.queued += size;
    return s.next_id++;
  }

  void cancel(uint64_t id) {
    auto &s = *state;
    std::lock_guard<std::mutex> lock(s.lock);
    // Only the worker appends. A BufferFull retry must not leave the same AU
    // in the queue twice, even if a different AU is being consumed now.
    if (s.expected.empty() || s.expected.back().id != id || (s.expected.size() == 1 && s.matched)) {
      s.fail("Starfish refused an AU already seen at the decoder");
      return;
    }
    s.queued -= s.expected.back().bytes.size();
    s.expected.pop_back();
  }

  const char *error() const {
    std::lock_guard<std::mutex> lock(state->lock);
    return state->failure;
  }
};

#endif
