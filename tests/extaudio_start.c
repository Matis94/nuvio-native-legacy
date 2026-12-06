#include "../src/extaudio_start.h"

#include <assert.h>
#include <stdio.h>

int main(void) {
  NvExtAudioStart check = {100, NV_EXTAUDIO_OPENING};
  assert(nv_extaudio_step(&check, 500, NV_EXTAUDIO_CHECK_OK) == NV_EXTAUDIO_READY);

  check = (NvExtAudioStart){100, NV_EXTAUDIO_OPENING};
  assert(nv_extaudio_step(&check, 10099, NV_EXTAUDIO_CHECK_PENDING) == NV_EXTAUDIO_OPENING);
  assert(nv_extaudio_step(&check, 10100, NV_EXTAUDIO_CHECK_PENDING) == NV_EXTAUDIO_ORIGINAL);

  check = (NvExtAudioStart){100, NV_EXTAUDIO_OPENING};
  assert(nv_extaudio_step(&check, 200, NV_EXTAUDIO_CHECK_PLACEHOLDER) == NV_EXTAUDIO_WAITING);
  assert(nv_extaudio_retry_seconds(&check, 200) == 5);
  assert(nv_extaudio_retry_seconds(&check, 5199) == 1);
  assert(nv_extaudio_step(&check, 5199, NV_EXTAUDIO_CHECK_PENDING) == NV_EXTAUDIO_WAITING);
  assert(nv_extaudio_step(&check, 5200, NV_EXTAUDIO_CHECK_PENDING) == NV_EXTAUDIO_REOPENING);
  assert(nv_extaudio_retry_seconds(&check, 5200) == 0);
  assert(nv_extaudio_step(&check, 8199, NV_EXTAUDIO_CHECK_OK) == NV_EXTAUDIO_READY);

  check = (NvExtAudioStart){UINT32_MAX - 100, NV_EXTAUDIO_WAITING};
  assert(nv_extaudio_retry_seconds(&check, 4898) == 1);
  assert(nv_extaudio_step(&check, 4899, NV_EXTAUDIO_CHECK_PENDING) == NV_EXTAUDIO_REOPENING);
  assert(nv_extaudio_step(&check, 7899, NV_EXTAUDIO_CHECK_OK) == NV_EXTAUDIO_ORIGINAL);

  check = (NvExtAudioStart){5200, NV_EXTAUDIO_REOPENING};
  assert(nv_extaudio_step(&check, 5300, NV_EXTAUDIO_CHECK_PLACEHOLDER) == NV_EXTAUDIO_ORIGINAL);
  assert(nv_extaudio_step(&check, 9000, NV_EXTAUDIO_CHECK_PENDING) == NV_EXTAUDIO_ORIGINAL);
  puts("external audio startup: first open, countdown, fresh retry, fallback and timeouts OK");
  return 0;
}
