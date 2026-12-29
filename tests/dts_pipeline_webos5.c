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

static void check(int version, char *error, int expect_standard, int expect_p7) {
  webos_major = version;
  standard_error = error;
  standard_loads = compat_loads = 0;
  dts_pipeline_available_esquecer();
  assert(!!dts_pipeline_available(0) == expect_standard);
  DtsPipeline *pipeline = dts_pipeline_create("app", "window", version, NULL, NULL);
  assert(!!pipeline == expect_standard);
  dts_pipeline_destroy(pipeline);
  assert(standard_loads == 2);
  assert(compat_loads == 0);

  assert(!!dts_pipeline_webos5_p7_available() == expect_p7);
  pipeline = dts_pipeline_create_webos5_p7("app", "window", NULL, NULL);
  assert(!!pipeline == (expect_p7 || expect_standard));
  dts_pipeline_destroy(pipeline);
  assert(standard_loads == (version == 5 ? 4 : 3));
  assert(compat_loads == (expect_p7 && !expect_standard ? 2 : 0));
  assert(!!dts_pipeline_available(0) == expect_standard);
}

int main(int argc, char **argv) {
  char missing_version[] = "libstdc++.so.6: version `GLIBCXX_3.4.29' not found";
  char other_error[] = "undefined symbol: fixture";
  assert(argc == 2);
  assert(setenv("NUVIO_DTS_ADAPTER_DIR", argv[1], 1) == 0);
  check(5, missing_version, 0, 1);
  check(5, NULL, 1, 1);
  check(5, other_error, 0, 0);
  check(6, missing_version, 0, 0);
  check(25, NULL, 1, 0);
  check(25, missing_version, 0, 0);
  check(0, NULL, 1, 0);
  puts("Starfish P7-only webOS 5 fallback and standard C5 adapter selection passed");
  return 0;
}
