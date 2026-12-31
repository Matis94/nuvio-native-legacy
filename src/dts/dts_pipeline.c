#define _POSIX_C_SOURCE 200809L
#include "dts_pipeline.h"
#include "../webosver.h"
#include "adapter/adapter.h"
#include <dlfcn.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <limits.h>
#include <pthread.h>
struct DtsPipeline { void *library, *native; const DtsAdapter *api; const char *error; };
typedef enum {
  ADAPTER_STANDARD_ONLY,
  ADAPTER_P7_COMPAT,
  ADAPTER_AUDIO_COMPAT
} AdapterFallback;

static void *load_adapter(const char *dir, const char *suffix, const char *name,
                          const DtsAdapter **api, int *needs_compat) {
  char path[PATH_MAX];
  void *library;
  const DtsAdapter *(*entry)(void);
  *api = NULL;
  if (snprintf(path, sizeof path, "%s%s/%s", dir, suffix, name) >= (int)sizeof path) return NULL;
  library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  if (!library) {
    const char *error = dlerror();
    if (needs_compat && error && strstr(error, "libstdc++.so.6") && strstr(error, "GLIBCXX_3.4.29") &&
        strstr(error, "not found")) *needs_compat = 1;
    fprintf(stderr, "[dts] adapter load failed: %s: %s\n", path, error ? error : "unknown error");
    return NULL;
  }
  *(void **)(&entry) = dlsym(library, "nuvio_dts_adapter_v2");
  if (!entry) goto fail;
  *api = entry();
  if (!*api || (*api)->abi != DTS_ADAPTER_ABI || (*api)->size != sizeof(DtsAdapter) ||
      !(*api)->probe || !(*api)->create || !(*api)->destroy || !(*api)->load ||
      !(*api)->feed || !(*api)->play || !(*api)->pause || !(*api)->flush ||
      !(*api)->eos || !(*api)->media_id || !(*api)->error || !(*api)->probe()) goto fail;
  return library;
fail:
  fprintf(stderr, "[dts] adapter unavailable: %s (ABI or firmware probe failed)\n", path);
  *api = NULL; dlclose(library); return NULL;
}
static void *open_adapter(int major, const DtsAdapter **api, AdapterFallback fallback) {
  char executable[PATH_MAX];
  const char *dir = getenv("NUVIO_DTS_ADAPTER_DIR");
  const char *suffix = "";
  int needs_compat = 0;
  void *library;
  *api = NULL;
  if (major == 0) {
    library = open_adapter(4, api, fallback);
    return library ? library : open_adapter(3, api, ADAPTER_STANDARD_ONLY);
  }
  if (major < 3) return NULL;
  if (!dir || !*dir) {
    ssize_t n = readlink("/proc/self/exe", executable, sizeof executable - 1);
    if (n <= 0) return NULL;
    executable[n] = 0;
    char *slash = strrchr(executable, '/');
    if (!slash) return NULL;
    *slash = 0;
    dir = executable;
    suffix = "/lib";
  }
  if (major == 3) return load_adapter(dir, suffix, "dts-starfish-webos3.so", api, NULL);
  library = load_adapter(dir, suffix, "dts-starfish-webos4.so", api,
                         fallback != ADAPTER_STANDARD_ONLY ? &needs_compat : NULL);
  if (!library && needs_compat) {
    library = load_adapter(dir, suffix, "dts-starfish-webos5-compat.so", api, NULL);
    if (library) {
      if (fallback == ADAPTER_P7_COMPAT)
        printf("[dv7] using dts-starfish-webos5-compat.so for P7 -> P8.1\n");
      else
        printf("[dts] using dts-starfish-webos5-compat.so for audio conversion\n");
      fflush(stdout);
    }
  }
  return library;
}
/* O SIM vale para o processo inteiro: o firmware nao muda com o app aberto e
 * nenhum ajuste muda o que a TV carrega. Antes cada video sondava de novo, e
 * no webOS 3 isso era um dlopen do webos4 que sempre falha (GLIBCXX_3.4.21)
 * mais o do webos3 e o da libplayerAPIs.
 * O NAO so fica guardado no webOS 3 ou anterior, onde nao ha conversao a
 * perder. No webOS 4+ (e com versao desconhecida) um nao pode ser passageiro
 * e guarda-lo desligaria o DTS ate reabrir o app: la cada video sonda de novo,
 * como sempre foi.
 * The P7 and legacy audio probes each have their own slot. A successful
 * compatibility probe cannot make the standard adapter appear available.
 * -1 = not cached.
 * A trava cobre dois fios perguntando juntos: o segundo espera o primeiro. */
static pthread_mutex_t sondaTrava = PTHREAD_MUTEX_INITIALIZER;
static int sondaResposta[] = {-1, -1, -1, -1, -1};
static int sondaPosicao(int major) { return major == 0 ? 0 : major == 3 ? 1 : 2; }
/* webOS da TV: a fonte unica do webosver.c (nyx, depois starfish-release).
 * 0 = nao deu para saber. */
static int sondaWebos(void) { return nv_webos_major(); }
static AdapterFallback audio_fallback(void) {
  int major = sondaWebos();
  return major == 5 || major == 6 ? ADAPTER_AUDIO_COMPAT : ADAPTER_STANDARD_ONLY;
}
static int sondar(int major, AdapterFallback fallback) {
  const DtsAdapter *api;
  void *lib = open_adapter(major, &api, fallback);
  if (!lib) return 0;
  printf("[dts] firmware adapter ready\n"); fflush(stdout);
  dlclose(lib); return 1;
}
static int adapter_available(int major, AdapterFallback fallback) {
  int i, r;
  if (major != 0 && major < 3) return 0;
  i = sondaPosicao(major);
  if (fallback == ADAPTER_P7_COMPAT) i = 3;
  if (fallback == ADAPTER_AUDIO_COMPAT) i = 4;
  pthread_mutex_lock(&sondaTrava);
  r = sondaResposta[i];
  if (r < 0) {
    int webos = sondaWebos();
    r = sondar(major, fallback);
    if (r || (webos > 0 && webos < 4)) sondaResposta[i] = r;
  }
  pthread_mutex_unlock(&sondaTrava);
  return r;
}
int dts_pipeline_available(int major) { return adapter_available(major, ADAPTER_STANDARD_ONLY); }
int dts_pipeline_audio_available(void) { return adapter_available(0, audio_fallback()); }
int dts_pipeline_webos5_p7_available(const char *exported_window) {
  return nv_webos_p7_compat_candidate(nv_webos_major(), exported_window) &&
         adapter_available(5, ADAPTER_P7_COMPAT);
}
void dts_pipeline_available_esquecer(void) {
  pthread_mutex_lock(&sondaTrava);
  for (size_t i = 0; i < sizeof sondaResposta / sizeof sondaResposta[0]; i++) sondaResposta[i] = -1;
  pthread_mutex_unlock(&sondaTrava);
}
static DtsPipeline *create_pipeline(const char *app, const char *window, int major,
                                    void (*event)(void *, const char *), void *user,
                                    AdapterFallback fallback) {
  DtsPipeline *p = calloc(1, sizeof *p);
  if (!p) return NULL;
  p->library = open_adapter(major, &p->api, fallback);
  if (!p->library) { free(p); return NULL; }
  p->native = p->api->create(app, window, event, user);
  if (!p->native) { dlclose(p->library); free(p); return NULL; }
  return p;
}
DtsPipeline *dts_pipeline_create(const char *app, const char *window, int major,
                                void (*event)(void *, const char *), void *user) {
  return create_pipeline(app, window, major, event, user, ADAPTER_STANDARD_ONLY);
}
DtsPipeline *dts_pipeline_create_audio(const char *app, const char *window, int major,
                                      void (*event)(void *, const char *), void *user) {
  return create_pipeline(app, window, major, event, user, audio_fallback());
}
DtsPipeline *dts_pipeline_create_p7(const char *app, const char *window, int major,
                                   void (*event)(void *, const char *), void *user) {
  int compat = (major == 0 || major == 5) && nv_webos_p7_compat_candidate(nv_webos_major(), window);
  return create_pipeline(app, window, major, event, user,
                         compat ? ADAPTER_P7_COMPAT : ADAPTER_STANDARD_ONLY);
}
void dts_pipeline_destroy(DtsPipeline *p) {
  if (!p) return;
  p->api->destroy(p->native); dlclose(p->library); free(p);
}
int dts_pipeline_load(DtsPipeline *p, const DtsMediaInfo *m, double t) {
  if (!p || !m) return 0;
  p->error = NULL;
  if (m->dovi_shvc) {
    int (*enable_shvc)(void *);
    *(void **)(&enable_shvc) = dlsym(p->library, "nuvio_dts_adapter_enable_shvc");
    if (!enable_shvc || !enable_shvc(p->native)) {
      p->error = "Native adapter cannot configure SHVC/FEL";
      return 0;
    }
  }
#ifdef NV_EARC_TEST
  if (m->earc_codec) {
    int (*setup)(void *, int, int, int);
    *(void **)(&setup) = dlsym(p->library, "nuvio_dts_adapter_earc_setup");
    if (!setup || !setup(p->native, m->earc_codec, m->earc_atmos, m->sample_rate)) {
      p->error = "eARC device or GStreamer initialization failed";
      return 0;
    }
  }
#endif
  return p->api->load(p->native,m,t);
}
#ifdef NV_EARC_TEST
int dts_pipeline_earc_available(int major) {
  const DtsAdapter *api;
  /* Playback passes 0 for automatic adapter selection. Use the actual OS for the eARC gate. */
  const int webos_major = major ? major : nv_webos_major();
  if (webos_major < 10) return 0;
  void *library = open_adapter(major, &api, ADAPTER_STANDARD_ONLY);
  if (!library) return 0;
  int (*probe)(void);
  *(void **)(&probe) = dlsym(library, "nuvio_dts_adapter_earc_probe");
  const int result = probe && probe();
  dlclose(library);
  return result;
}
int dts_pipeline_earc_step(DtsPipeline *p) {
  int (*step)(void *);
  if (!p) return 0;
  *(void **)(&step) = dlsym(p->library, "nuvio_dts_adapter_earc_step");
  return step && step(p->native);
}
#endif
#ifdef NV_DV_FEL
void dts_pipeline_enable_fel_diagnostics(DtsPipeline *p) {
  if (!p) return;
  void (*enable)(void *);
  *(void **)(&enable) = dlsym(p->library, "nuvio_dts_adapter_enable_fel_diagnostics");
  if (enable) enable(p->native);
}

int dts_pipeline_trace_scene(DtsPipeline *p, double position) {
  if (!p) return 0;
  int (*trace_scene)(void *, double);
  *(void **)(&trace_scene) = dlsym(p->library, "nuvio_dts_adapter_trace_scene");
  return trace_scene && trace_scene(p->native, position);
}
#endif
int dts_pipeline_feed(DtsPipeline *p, const DtsFrame *f) { return p && f ? p->api->feed(p->native,f) : -1; }
int dts_pipeline_play(DtsPipeline *p) { return p ? p->api->play(p->native) : 0; }
int dts_pipeline_pause(DtsPipeline *p) { return p ? p->api->pause(p->native) : 0; }
int dts_pipeline_flush(DtsPipeline *p, double t) { return p ? p->api->flush(p->native,t) : 0; }
int dts_pipeline_eos(DtsPipeline *p) { return p ? p->api->eos(p->native) : 0; }
const char *dts_pipeline_media_id(DtsPipeline *p) { return p ? p->api->media_id(p->native) : ""; }
const char *dts_pipeline_error(DtsPipeline *p) {
  if (!p) return "native DTS adapter unavailable or ABI mismatch";
  return p->error ? p->error : p->api->error(p->native);
}

int dts_pipeline_volume(DtsPipeline *p, int pct) {
  return p && p->api->volume ? p->api->volume(p->native, pct) : 0;
}
