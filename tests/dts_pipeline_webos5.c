#define _POSIX_C_SOURCE 200809L
#include "dts/dts_pipeline.h"
#include "webosver.h"
#include <assert.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int webos_major, standard_loads, compat_loads;
static char *standard_error, *pending_error;

int nv_webos_major(void) { return webos_major; }

void *__real_dlopen(const char *path, int flags);
char *__real_dlerror(void);

void *__wrap_dlopen(const char *path, int flags) {
  const char *name = strrchr(path, '/');
  if (name && !strcmp(name, "/dts-starfish-webos4.so")) {
    standard_loads++;
    if (standard_error) {
      pending_error = standard_error;
      return NULL;
    }
  }
  if (name && !strcmp(name, "/dts-starfish-webos5-compat.so")) compat_loads++;
  return __real_dlopen(path, flags);
}

char *__wrap_dlerror(void) {
  if (!pending_error) return __real_dlerror();
  char *error = pending_error;
  pending_error = NULL;
  return error;
}

static void check(int version, const char *window, char *error, int expect_standard,
                  int expect_p7_compat, int expect_audio_compat) {
  webos_major = version;
  standard_error = error;
  standard_loads = compat_loads = 0;
  dts_pipeline_available_esquecer();
  assert(!!dts_pipeline_available(0) == expect_standard);
  DtsPipeline *pipeline = dts_pipeline_create("app", window, 0, NULL, NULL);
  assert(!!pipeline == expect_standard);
  dts_pipeline_destroy(pipeline);
  assert(standard_loads == 2);
  assert(compat_loads == 0);

  const int p7_candidate = version == 5 || (version == 0 && *window);
  assert(!!dts_pipeline_webos5_p7_available(window) == (p7_candidate && (expect_standard || expect_p7_compat)));
  pipeline = dts_pipeline_create_p7("app", window, 0, NULL, NULL);
  assert(!!pipeline == (expect_standard || expect_p7_compat));
  dts_pipeline_destroy(pipeline);
  assert(standard_loads == 3 + p7_candidate);
  assert(compat_loads == 2 * expect_p7_compat);

  assert(!!dts_pipeline_audio_available() == (expect_standard || expect_audio_compat));
  assert(compat_loads == 2 * expect_p7_compat + expect_audio_compat);
  assert(!!dts_pipeline_audio_available() == (expect_standard || expect_audio_compat));
  assert(compat_loads == 2 * expect_p7_compat + expect_audio_compat);
  pipeline = dts_pipeline_create_audio("app", window, 0, NULL, NULL);
  assert(!!pipeline == (expect_standard || expect_audio_compat));
  dts_pipeline_destroy(pipeline);
  assert(compat_loads == 2 * (expect_p7_compat + expect_audio_compat));
  assert(!!dts_pipeline_available(0) == expect_standard);
}

int main(int argc, char **argv) {
  char missing_version[] = "libstdc++.so.6: version `GLIBCXX_3.4.29' not found";
  char other_error[] = "undefined symbol: fixture";
  const char *window = "_Window_Id_3";
  assert(argc == 2);
  assert(setenv("NUVIO_DTS_ADAPTER_DIR", argv[1], 1) == 0);
  check(5, window, missing_version, 0, 1, 1);
  check(5, window, NULL, 1, 0, 0);
  check(5, window, other_error, 0, 0, 0);
  check(6, window, missing_version, 0, 0, 1);
  check(6, window, NULL, 1, 0, 0);
  check(6, window, other_error, 0, 0, 0);
  check(4, window, missing_version, 0, 0, 0);
  check(7, window, missing_version, 0, 0, 0);
  check(8, window, missing_version, 0, 0, 0);
  for (int version = 9; version <= 11; version++) {
    check(version, window, NULL, 1, 0, 0);
    check(version, window, missing_version, 0, 0, 0);
  }
  check(0, window, missing_version, 0, 1, 0);
  check(0, window, other_error, 0, 0, 0);
  check(0, window, NULL, 1, 0, 0);
  check(0, "", missing_version, 0, 0, 0);
  puts("Starfish webOS 5/6 audio fallback, P7 fallback and standard C4/C5 adapter selection passed");
  return 0;
}
