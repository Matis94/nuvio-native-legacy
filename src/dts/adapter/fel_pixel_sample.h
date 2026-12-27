#ifndef NV_FEL_PIXEL_SAMPLE_H
#define NV_FEL_PIXEL_SAMPLE_H

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

enum class FelPixelFormat { Unknown, I420, NV12, P010 };
constexpr unsigned fel_pixel_cols = 17, fel_pixel_rows = 13;
constexpr unsigned fel_plane_samples = fel_pixel_cols * fel_pixel_rows;

struct FelPixelPlane {
  std::array<uint16_t, fel_plane_samples> values{};
  uint32_t hash = 2166136261u;
  unsigned low = 1023, high = 0, sum = 0;

  void put(unsigned i, unsigned value) {
    values[i] = value;
    hash = (hash ^ value) * 16777619u;
    low = std::min(low, value);
    high = std::max(high, value);
    sum += value;
  }
};

struct FelPixelSample {
  uint64_t pts = UINT64_MAX;
  int width = 0, height = 0;
  FelPixelFormat format = FelPixelFormat::Unknown;
  const char *layout = nullptr;
  std::array<FelPixelPlane, 3> planes;
};

static inline bool fel_sample_plane(FelPixelPlane &out, const uint8_t *map, size_t size,
                                    const uint8_t *plane, int stride, unsigned w, unsigned h,
                                    unsigned step, unsigned offset, bool ten_bit) {
  const auto base = reinterpret_cast<uintptr_t>(map);
  const auto start = reinterpret_cast<uintptr_t>(plane);
  const size_t row = size_t(w) * step;
  if (!map || !plane || !w || !h || start < base || start - base > size || stride <= 0 ||
      size_t(stride) < row || uint64_t(h - 1) * stride + row > size - (start - base))
    return false;
  unsigned i = 0;
  for (unsigned y = 0; y < fel_pixel_rows; ++y) {
    const auto *line = plane + (size_t(h) * (2 * y + 1) / (2 * fel_pixel_rows)) * stride;
    for (unsigned x = 0; x < fel_pixel_cols; ++x) {
      const auto *pixel = line + (size_t(w) * (2 * x + 1) / (2 * fel_pixel_cols)) * step + offset;
      const unsigned value = ten_bit ? ((unsigned(pixel[1]) << 8) | pixel[0]) >> 6 : pixel[0];
      out.put(i++, value);
    }
  }
  return true;
}

struct FelPixelDelta {
  bool comparable = false;
  std::array<unsigned, 3> total{}, peak{}, changed{};
};

static inline FelPixelDelta fel_pixel_delta(const FelPixelSample &a, const FelPixelSample &b) {
  FelPixelDelta d;
  if (!a.layout || !b.layout || a.pts != b.pts || a.format != b.format ||
      a.width != b.width || a.height != b.height) return d;
  d.comparable = true;
  for (unsigned p = 0; p < 3; ++p) {
    for (unsigned i = 0; i < fel_plane_samples; ++i) {
      const unsigned x = a.planes[p].values[i], y = b.planes[p].values[i];
      const unsigned diff = x > y ? x - y : y - x;
      d.total[p] += diff;
      d.peak[p] = std::max(d.peak[p], diff);
      d.changed[p] += diff != 0;
    }
  }
  return d;
}

struct FelPixelMatches {
  FelPixelDelta path, modes;
};

/* Keep enough sparse samples for successive tests in one app process.
 * Local path comparisons require the same pipeline instance. Cross-mode
 * comparisons require the same source, tap and exact native output PTS. */
class FelPixelCompare {
  struct Entry {
    uint64_t source = 0;
    unsigned session = 0;
    bool whole = false, renderer = false;
    FelPixelSample pixels;
  };
  std::mutex lock;
  std::array<Entry, 384> recent;
  unsigned next = 0;

public:
  FelPixelMatches add(uint64_t source, unsigned session, bool whole, bool renderer,
                      const FelPixelSample &sample) {
    std::lock_guard<std::mutex> guard(lock);
    FelPixelMatches out;
    for (unsigned i = 0; i < recent.size(); ++i) {
      const auto &old = recent[(next + recent.size() - 1 - i) % recent.size()];
      if (!old.session || old.pixels.pts != sample.pts) continue;
      if (!out.path.comparable && old.session == session && old.renderer != renderer)
        out.path = fel_pixel_delta(old.pixels, sample);
      if (!out.modes.comparable && source && old.source == source &&
          old.whole != whole && old.renderer == renderer)
        out.modes = fel_pixel_delta(old.pixels, sample);
      if (out.path.comparable && out.modes.comparable) break;
    }
    auto &entry = recent[next];
    entry.source = source;
    entry.session = session;
    entry.whole = whole;
    entry.renderer = renderer;
    entry.pixels = sample;
    next = (next + 1) % recent.size();
    return out;
  }
};

#endif
