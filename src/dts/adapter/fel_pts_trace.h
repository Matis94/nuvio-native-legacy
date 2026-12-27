#ifndef NV_FEL_PTS_TRACE_H
#define NV_FEL_PTS_TRACE_H

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>

struct FelPtsEntry {
  uint64_t pts, dts, duration, arrival_us;
  unsigned flags;

  const char *order_after(uint64_t previous) const {
    if (pts == UINT64_MAX) return "missing";
    if (previous == UINT64_MAX) return "start";
    if (pts == previous) return "repeat";
    return pts < previous ? "backward" : "forward";
  }
};

/* Store the order in which the pad actually saw buffers. The wall-clock
 * window stays valid even when PTS jumps. Only the worker prints the trace. */
struct FelPtsWindow {
  using Clock = std::chrono::steady_clock;
  enum { max_frames = 384, window_ms = 5000 };
  std::array<FelPtsEntry, max_frames> entries;
  const char *end_reason = nullptr;
  unsigned count = 0, emitted = 0;
  bool end_emitted = false;

  bool open() const { return !end_reason; }

  void record(uint64_t pts, uint64_t dts, uint64_t duration, unsigned flags,
              uint64_t arrival_us) {
    if (!open()) return;
    if (count && arrival_us - entries[0].arrival_us >= window_ms * UINT64_C(1000)) {
      end_reason = "five-seconds";
      return;
    }
    entries[count++] = {pts, dts, duration, arrival_us, flags};
    if (count == max_frames) end_reason = "buffer-limit";
  }

  static const char *format_time(uint64_t value, char (&text)[24]) {
    if (value == UINT64_MAX) return "none";
    std::snprintf(text, sizeof text, "%llu", (unsigned long long)value);
    return text;
  }

  void print(unsigned begin, unsigned end, unsigned session, const char *mode,
             const char *side, unsigned pad) const {
    uint64_t previous = begin ? entries[begin - 1].pts : UINT64_MAX;
    for (unsigned i = begin; i < end; ++i) {
      const auto &e = entries[i];
      char pts[24], dts[24], duration[24];
      std::printf("[fel-pts] session=%u mode=%s side=%s pad=%u seq=%u pts_ns=%s dts_ns=%s duration_ns=%s at_us=%llu flags=0x%x order=%s\n",
                  session, mode, side, pad, i + 1, format_time(e.pts, pts),
                  format_time(e.dts, dts), format_time(e.duration, duration),
                  (unsigned long long)e.arrival_us, e.flags, e.order_after(previous));
      previous = e.pts;
    }
  }
};

#endif
