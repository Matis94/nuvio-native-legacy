#include "memlog.h"
#include <stdio.h>
#include <string.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

#ifdef NV_RAM_TEST
#include <dirent.h>
#include <strings.h>
#include <time.h>
#endif

static void (*avisoCb)(void);   // memlog_quando_aviso (fio principal)

#if defined(__linux__) && !defined(__EMSCRIPTEN__)
static int abaixo; // Compartilhado por FPS e player, ambos no fio principal.

static long lerKB(const char *path, const char *campo) {
  FILE *f = fopen(path, "r");
  char linha[256], chave[64], unidade[8], sobra;
  long kb = -1, valor;
  if (!f) return -1;
  while (fgets(linha, sizeof linha, f)) {
    if (sscanf(linha, "%63s %ld %7s %c", chave, &valor, unidade, &sobra) == 3 &&
        !strcmp(chave, campo) && !strcmp(unidade, "kB") && valor >= 0) {
      kb = valor;
      break;
    }
  }
  fclose(f);
  return kb;
}
#endif

#ifdef NV_HTTP_BUFFER_DIAG
void memlog_ler(MemlogInfo *info) {
  if (!info) return;
  *info = (MemlogInfo){ -1, -1, -1, -1 };
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
  info->rss_kib = lerKB("/proc/self/status", "VmRSS:");
  info->peak_kib = lerKB("/proc/self/status", "VmHWM:");
  info->available_kib = lerKB("/proc/meminfo", "MemAvailable:");
  info->total_kib = lerKB("/proc/meminfo", "MemTotal:");
#endif
}

#endif

#ifdef NV_RAM_TEST
unsigned long long memlog_ram_ms(void) {
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t)) return 0;
  return (unsigned long long)t.tv_sec * 1000 + (unsigned long long)t.tv_nsec / 1000000;
}

/* Linux exposes KiB under the name kB. A field missing on older TVs stays -1. */
static void ram_fields(const char *path, const char *const *keys, long *values, size_t count) {
  char line[256], key[64], unit[8];
  FILE *f = fopen(path, "r");
  for (size_t i = 0; i < count; ++i) values[i] = -1;
  if (!f) return;
  while (fgets(line, sizeof line, f)) {
    long value;
    if (sscanf(line, "%63s %ld %7s", key, &value, unit) != 3 || strcmp(unit, "kB")) continue;
    for (size_t i = 0; i < count; ++i)
      if (!strcmp(key, keys[i])) { values[i] = value; break; }
  }
  fclose(f);
}

static int ram_process_group(const char *name) {
  if (!strncasecmp(name, "piccap", 6)) return 0;
  if (!strncasecmp(name, "hyperhdr", 8) || !strncasecmp(name, "hyperion", 8)) return 1;
  if (!strncasecmp(name, "umediaserver", 12) || !strncasecmp(name, "starfish", 8) ||
      !strncasecmp(name, "media-pipeline", 14) || !strncasecmp(name, "mediapipeline", 13)) return 2;
  return -1;
}

static void ram_processes(unsigned long long ms) {
  DIR *proc = opendir("/proc");
  struct dirent *entry;
  long rss[3] = { 0 }, anon[3] = { 0 };
  int matched[3] = { 0 }, measured[3] = { 0 }, anonMeasured[3] = { 0 }, unreadable = 0;
  if (!proc) { printf("[ram-procs] ms=%llu proc=unavailable\n", ms); return; }
  while ((entry = readdir(proc))) {
    char path[64], line[160], name[64];
    size_t n = strspn(entry->d_name, "0123456789");
    if (!n || n > 10 || entry->d_name[n]) continue;
    snprintf(path, sizeof path, "/proc/%.*s/status", (int)n, entry->d_name);
    FILE *f = fopen(path, "r");
    if (!f) { ++unreadable; continue; }
    int group = -1;
    if (fgets(line, sizeof line, f) && sscanf(line, "Name: %63s", name) == 1)
      group = ram_process_group(name);
    if (group >= 0) {
      ++matched[group];
      while (fgets(line, sizeof line, f)) {
        long value;
        if (sscanf(line, "VmRSS: %ld", &value) == 1) { rss[group] += value; ++measured[group]; }
        if (sscanf(line, "RssAnon: %ld", &value) == 1) { anon[group] += value; ++anonMeasured[group]; }
      }
    }
    fclose(f);
  }
  closedir(proc);
  static const char *const names[] = { "piccap", "hyperhdr/hyperion", "webos-media" };
  for (int i = 0; i < 3; ++i)
    printf("[ram-procs] ms=%llu group=%s matched=%d rssSources=%d rssKiB=%ld anonSources=%d anonKiB=%ld unreadable=%d\n",
           ms, names[i], matched[i], measured[i], measured[i] ? rss[i] : -1,
           anonMeasured[i], anonMeasured[i] ? anon[i] : -1, unreadable);
}

void memlog_ram_amostra(const char *event, double pos, int processes) {
  static const char *const system[] = {
    "MemAvailable:", "MemFree:", "Cached:", "Shmem:", "SReclaimable:", "SUnreclaim:",
    "SwapTotal:", "SwapFree:", "CmaFree:", "Unevictable:"
  };
  static const char *const self[] = { "VmRSS:", "RssAnon:", "RssFile:", "RssShmem:", "VmSwap:", "VmHWM:" };
  long m[sizeof system / sizeof *system], p[sizeof self / sizeof *self];
  unsigned long long ms = memlog_ram_ms();
  ram_fields("/proc/meminfo", system, m, sizeof m / sizeof *m);
  ram_fields("/proc/self/status", self, p, sizeof p / sizeof *p);
  printf("[ram] ms=%llu event=%s pos=%.3f availableKiB=%ld freeKiB=%ld cachedKiB=%ld shmemKiB=%ld "
         "reclaimableSlabKiB=%ld unreclaimableSlabKiB=%ld swapTotalKiB=%ld swapFreeKiB=%ld cmaFreeKiB=%ld unevictableKiB=%ld "
         "appRssKiB=%ld appAnonKiB=%ld appFileKiB=%ld appShmemKiB=%ld appSwapKiB=%ld appPeakKiB=%ld\n",
         ms, event, pos, m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9],
         p[0], p[1], p[2], p[3], p[4], p[5]);
  if (processes) ram_processes(ms);
  fflush(stdout);
}

void memlog_ram_evento(const char *event, unsigned generation) {
  printf("[ram-event] ms=%llu event=%s subGen=%u appRssKiB=%ld availableKiB=%ld\n",
         memlog_ram_ms(), event, generation, lerKB("/proc/self/status", "VmRSS:"),
         lerKB("/proc/meminfo", "MemAvailable:"));
  fflush(stdout);
}
#endif

void memlog_amostra(char *sufixo, size_t tamanho) {
  if (!tamanho) return;
  sufixo[0] = 0;
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
  long rss = lerKB("/proc/self/status", "VmRSS:");
  long disponivel = lerKB("/proc/meminfo", "MemAvailable:");
  if (rss < 0 || disponivel < 0) return;
  snprintf(sufixo, tamanho, " | mem=%.1f/%.1fMB", rss / 1024.0, disponivel / 1024.0);
  if (disponivel < MEMLOG_PISO_MB * 1024 && !abaixo) {
    printf("[mem] aviso MemAvailable<%dMB mem=%.1f/%.1fMB\n", MEMLOG_PISO_MB, rss / 1024.0, disponivel / 1024.0);
    fflush(stdout);
    if (avisoCb) avisoCb();   // texturas + mkvass + texto + libass + heap
    else memlog_devolver();
  }
  abaixo = disponivel < MEMLOG_PISO_MB * 1024;
#endif
}

int memlog_pouca_memoria(void) {
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
  long kb = lerKB("/proc/meminfo", "MemAvailable:");
  return kb >= 0 && kb < MEMLOG_PISO_MB * 1024;
#else
  return 0;
#endif
}

// Mesma regra do NvPlayer.poucaRamAparelho: ate 3 GiB de RAM total. So Android.
int memlog_android_fraco(void) {
#if defined(__ANDROID__)
  static int fraco = -1;
  if (fraco < 0) {
    long kb = lerKB("/proc/meminfo", "MemTotal:");
    fraco = kb > 0 && kb <= 3L * 1024 * 1024;
  }
  return fraco;
#else
  return 0;
#endif
}

long memlog_livre_mb(void) {
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
  long kb = lerKB("/proc/meminfo", "MemAvailable:");
  return kb >= 0 ? kb / 1024 : -1;
#else
  return -1;
#endif
}

long memlog_total_mb(void) {
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
  long kb = lerKB("/proc/meminfo", "MemTotal:");
  return kb >= 0 ? kb / 1024 : -1;
#else
  return -1;
#endif
}

void memlog_evento(const char *evento) {
  char sufixo[96];
  memlog_amostra(sufixo, sizeof sufixo);
  if (*sufixo) {
    printf("[mem] %s%s\n", evento, sufixo + 2);
    fflush(stdout);
  }
}

// #415 (LG G4, webOS 9): a sessao de video deixava o rss em 524 MB com o player
// fechado e o gpu-cache parado — heap livre que o glibc segura. Devolve ao
// sistema no aviso e ao fechar o player. Sem glibc (Android, WASM), nada.
void memlog_devolver(void) {
#ifdef __GLIBC__
  malloc_trim(0);
#endif
}

void memlog_quando_aviso(void (*cb)(void)) { avisoCb = cb; }

int memlog_pode_reabrir(long (*livre)(void), void (*aliviar)(void)) {
  long mb = livre();
  if (mb < 0 || mb >= MEMLOG_PISO_MB) return 1;
  aliviar();
  mb = livre();
  return mb < 0 || mb >= MEMLOG_PISO_MB;
}
