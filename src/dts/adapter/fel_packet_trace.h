#ifndef NV_FEL_PACKET_TRACE_H
#define NV_FEL_PACKET_TRACE_H

#include <cstddef>
#include <cstdint>
#include <cstdio>

constexpr unsigned fel_trace_limit = 160;
constexpr size_t fel_trace_max_bytes = 16u * 1024u * 1024u;

/* Non-cryptographic fingerprints. Include the NAL headers and coded bytes;
 * ignore framing, padding, and unrelated metadata. */
struct FelTraceDigest {
  unsigned nals = 0;
  uint64_t hash = UINT64_C(14695981039346656037);

  void add(uint64_t value) {
    ++nals;
    hash = (hash ^ value) * UINT64_C(1099511628211);
  }
};

struct FelTracePayload {
  FelTraceDigest layer[2], rpu, ordered;
  unsigned other_vcl = 0;
};

struct FelTracePacket {
  FelTracePayload packet, cumulative;
  bool valid = false;
};

static inline size_t fel_trace_start_code(const uint8_t *data, size_t size, size_t from) {
  while (from + 2 < size && (data[from] || data[from + 1] || data[from + 2] != 1))
    ++from;
  return from + 2 < size ? from : size;
}

static inline FelTracePacket fel_trace_inspect(const uint8_t *data, size_t size, unsigned length_width,
                                               const FelTracePayload &before) {
  FelTracePacket result;
  result.cumulative = before;
  if (!data || size < 2 || size > fel_trace_max_bytes || length_width > 4)
    return result;

  size_t cursor = 0;
  if (!length_width) {
    cursor = fel_trace_start_code(data, size, 0);
    if (cursor == size) return result;
    for (size_t i = 0; i < cursor; ++i)
      if (data[i]) return result;
  }
  while (cursor < size) {
    size_t start, end;
    if (length_width) {
      if (size - cursor < length_width) return result;
      size_t length = 0;
      for (unsigned i = 0; i < length_width; ++i)
        length = (length << 8) | data[cursor++];
      if (length < 2 || length > size - cursor) return result;
      start = cursor;
      cursor = end = start + length;
    } else {
      start = cursor + 3;
      cursor = end = fel_trace_start_code(data, size, start);
      if (end - start < 2) return result;
    }
    const unsigned type = (data[start] >> 1) & 63;
    const unsigned layer = ((data[start] & 1) << 5) | (data[start + 1] >> 3);
    const bool vcl = type < 32;
    if (vcl && layer > 1) {
      ++result.packet.other_vcl;
      ++result.cumulative.other_vcl;
    }
    if ((vcl && layer < 2) || type == 62) {
      while (end > start + 2 && !data[end - 1]) --end;
      uint64_t hash = UINT64_C(14695981039346656037);
      for (size_t i = start; i < end; ++i)
        hash = (hash ^ data[i]) * UINT64_C(1099511628211);
      (vcl ? result.packet.layer[layer] : result.packet.rpu).add(hash);
      (vcl ? result.cumulative.layer[layer] : result.cumulative.rpu).add(hash);
      result.packet.ordered.add(hash);
      result.cumulative.ordered.add(hash);
    }
  }
  result.valid = true;
  return result;
}

struct FelTraceWindow {
  FelTracePayload total;
  unsigned buffers = 0, invalid = 0;

  void record(const char *side, unsigned id, uint64_t pts, size_t size,
              const char *role, unsigned flags, const FelTracePacket &sample) {
    if (buffers >= fel_trace_limit) return;
    ++buffers;
    if (!sample.valid) {
      ++invalid;
      std::printf("[fel-trace] id=%u side=%s seq=%u pts_ns=%llu bytes=%zu status=unreadable\n",
                  id, side, buffers, (unsigned long long)pts, size);
      return;
    }
    total = sample.cumulative;
    const auto &p = sample.packet;
    std::printf("[fel-trace] id=%u side=%s seq=%u pts_ns=%llu bytes=%zu role=%s flags=%x "
                "v0=%u/%016llx v1=%u/%016llx rpu62=%u/%016llx other=%u order=%016llx "
                "running=%u/%016llx\n",
                id, side, buffers, (unsigned long long)pts, size, role, flags,
                p.layer[0].nals, (unsigned long long)p.layer[0].hash,
                p.layer[1].nals, (unsigned long long)p.layer[1].hash,
                p.rpu.nals, (unsigned long long)p.rpu.hash, p.other_vcl,
                (unsigned long long)p.ordered.hash, total.ordered.nals, (unsigned long long)total.ordered.hash);
  }

  void summary(const char *side, unsigned id) const {
    std::printf("[fel-trace] id=%u side=%s summary buffers=%u invalid=%u v0=%u/%016llx "
                "v1=%u/%016llx rpu62=%u/%016llx other=%u order=%016llx\n",
                id, side, buffers, invalid,
                total.layer[0].nals, (unsigned long long)total.layer[0].hash,
                total.layer[1].nals, (unsigned long long)total.layer[1].hash,
                total.rpu.nals, (unsigned long long)total.rpu.hash, total.other_vcl,
                (unsigned long long)total.ordered.hash);
    std::fflush(stdout);
  }
};

#endif
