#ifndef NV_FEL_GST_ABI_H
#define NV_FEL_GST_ABI_H

#include <cstddef>
#include <cstdint>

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
  uint64_t pts, dts, duration;
};
struct MapInfo {
  void *memory;
  int flags;
  uint8_t *data;
  size_t size, maxsize;
  void *user_data[4], *reserved[4];
};
struct ProbeInfo {
  unsigned type;
  unsigned long id;
  void *data;
};
struct ProbeWithFlow {
  unsigned type;
  unsigned long id;
  void *data;
  uint64_t offset;
  unsigned size;
  union {
    void *reserved[4];
    int flow;
  } abi;
};
struct EventHead {
  MiniObject mini_object;
  unsigned type;
};
constexpr unsigned buffer = 1u << 4, buffer_list = 1u << 5, event_downstream = 1u << 6, event_flush = 1u << 8;
constexpr unsigned event_sticky = 1u << 3;
constexpr unsigned stream_start = (40u << 8) | 14u, caps = (50u << 8) | 14u, segment = (70u << 8) | 14u;
constexpr unsigned flush_stop = (20u << 8) | 7u;
constexpr int flow_ok = 0, flow_not_negotiated = -4, flow_flushing = -2;
constexpr unsigned discont = 1u << 6, delta_unit = 1u << 13;
constexpr unsigned memory_readonly = 1u << 1;
constexpr int probe_drop = 0, probe_ok = 1, probe_handled = 4, map_read = 1;
}

#endif
