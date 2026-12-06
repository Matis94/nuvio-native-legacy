#ifndef NV_EXTAUDIO_START_H
#define NV_EXTAUDIO_START_H

#include <stdint.h>

enum {
  NV_EXTAUDIO_CHECK_OK = 1,
  NV_EXTAUDIO_CHECK_PENDING = 0,
  NV_EXTAUDIO_CHECK_FAILED = -1,
  NV_EXTAUDIO_CHECK_PLACEHOLDER = -3
};

enum {
  NV_EXTAUDIO_OPENING,
  NV_EXTAUDIO_WAITING,
  NV_EXTAUDIO_REOPENING,
  NV_EXTAUDIO_READY,
  NV_EXTAUDIO_ORIGINAL
};

#define NV_EXTAUDIO_FIRST_MS 10000u
#define NV_EXTAUDIO_WAIT_MS 5000u
#define NV_EXTAUDIO_SECOND_MS 3000u

typedef struct {
  uint32_t since;
  int phase;
} NvExtAudioStart;

static inline int nv_extaudio_step(NvExtAudioStart *check, uint32_t now, int result) {
  uint32_t elapsed = now - check->since;
  switch (check->phase) {
    case NV_EXTAUDIO_OPENING:
      if (result == NV_EXTAUDIO_CHECK_PLACEHOLDER) {
        check->since = now;
        return check->phase = NV_EXTAUDIO_WAITING;
      }
      if (result == NV_EXTAUDIO_CHECK_PENDING && elapsed < NV_EXTAUDIO_FIRST_MS)
        return check->phase;
      break;
    case NV_EXTAUDIO_WAITING:
      if (elapsed < NV_EXTAUDIO_WAIT_MS) return check->phase;
      check->since = now;
      return check->phase = NV_EXTAUDIO_REOPENING;
    case NV_EXTAUDIO_REOPENING:
      if (elapsed >= NV_EXTAUDIO_SECOND_MS) return check->phase = NV_EXTAUDIO_ORIGINAL;
      if (result == NV_EXTAUDIO_CHECK_PENDING) return check->phase;
      break;
    default:
      return check->phase;
  }
  return check->phase = result == NV_EXTAUDIO_CHECK_OK ? NV_EXTAUDIO_READY : NV_EXTAUDIO_ORIGINAL;
}

static inline unsigned nv_extaudio_retry_seconds(const NvExtAudioStart *check, uint32_t now) {
  uint32_t elapsed = now - check->since;
  if (check->phase != NV_EXTAUDIO_WAITING || elapsed >= NV_EXTAUDIO_WAIT_MS) return 0;
  return (NV_EXTAUDIO_WAIT_MS - elapsed + 999u) / 1000u;
}

#endif
