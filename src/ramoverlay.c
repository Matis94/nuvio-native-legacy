#ifdef NV_HTTP_BUFFER_DIAG
#include "ramoverlay.h"
#include "memlog.h"
#include "gfx.h"
#include "text.h"
#include <stdio.h>
#if defined(NV_WEBOS) && defined(NV_FEL_TEST)
#include "video.h"
#include <ctype.h>
#include <glob.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
  double app_ms;
  unsigned long long total, idle;
} CpuSample;

static CpuSample cpu_sample(void) {
  CpuSample sample = { .app_ms = -1 };
  struct timespec time;
  if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &time) == 0)
    sample.app_ms = time.tv_sec * 1000.0 + time.tv_nsec / 1000000.0;
  FILE *fp = fopen("/proc/stat", "r");
  if (fp) {
    unsigned long long user, nice, system, idle, wait, irq, softirq, steal;
    if (fscanf(fp, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
        &user, &nice, &system, &idle, &wait, &irq, &softirq, &steal) == 8) {
      sample.idle = idle + wait;
      sample.total = user + nice + system + sample.idle + irq + softirq + steal;
    }
    fclose(fp);
  }
  return sample;
}

static int gpu_load(const char *path) {
  char line[64];
  if (!path[0]) return -1;
  FILE *fp = fopen(path, "r");
  if (!fp) return -1;
  int read = fgets(line, sizeof line, fp) != NULL;
  fclose(fp);
  if (!read) return -1;
  char *end;
  long percent = strtol(line, &end, 10);
  if (end == line || percent < 0 || percent > 100) return -1;
  while (isspace((unsigned char)*end)) ++end;
  if (*end == '%') ++end;
  else if (!strstr(path, "busy_percent")) return -1;
  while (isspace((unsigned char)*end)) ++end;
  return *end ? -1 : (int)percent;
}

/* Probe only GPU load counters, never substitute clock frequency for load.
 * Drivers without an accessible percentage leave the field unavailable. */
static void gpu_find(char *path, size_t cap) {
  static const char *patterns[] = {
    "/sys/class/drm/card*/device/gpu_busy_percent",
    "/sys/class/misc/mali*/device/utilisation",
    "/sys/class/misc/mali*/device/utilization",
    "/sys/class/devfreq/*gpu*/load",
    "/sys/class/devfreq/*mali*/load",
  };
  path[0] = 0;
  for (size_t i = 0; i < sizeof patterns / sizeof *patterns && !path[0]; ++i) {
    glob_t files = {0};
    if (glob(patterns[i], 0, NULL, &files) == 0) {
      for (size_t j = 0; j < files.gl_pathc; ++j) {
        const char *candidate = files.gl_pathv[j];
        if (strlen(candidate) < cap && gpu_load(candidate) >= 0) {
          snprintf(path, cap, "%s", candidate);
          break;
        }
      }
    }
    globfree(&files);
  }
}

static void performance_line(char *out, size_t cap, uint32_t elapsed, int sampled) {
  static CpuSample prev;
  static char gpu_path[256];
  CpuSample cpu = cpu_sample();
  char app[20] = "n/a", tv[20] = "n/a", gpu[20] = "n/a";
  if (!sampled) gpu_find(gpu_path, sizeof gpu_path);
  if (sampled && elapsed && prev.app_ms >= 0 && cpu.app_ms >= prev.app_ms)
    snprintf(app, sizeof app, "%.0f%%", (cpu.app_ms - prev.app_ms) * 100 / elapsed);
  if (sampled && prev.total && cpu.total > prev.total && cpu.idle >= prev.idle &&
      cpu.idle - prev.idle <= cpu.total - prev.total) {
    double idle = (double)(cpu.idle - prev.idle) / (cpu.total - prev.total);
    snprintf(tv, sizeof tv, "%.0f%%", (1.0 - idle) * 100);
  }
  prev = cpu;
  int load = gpu_load(gpu_path);
  if (load >= 0) snprintf(gpu, sizeof gpu, "%d%%", load);
  snprintf(out, cap, "CPU app: %s | CPU TV: %s | GPU: %s", app, tv, gpu);
}
#endif

void ramoverlay_desenhar(uint32_t now, int enabled) {
  static int sampled;
  static uint32_t sampled_at;
  static MemlogInfo memory;
  static char line1[128], line2[128];
#if defined(NV_WEBOS) && defined(NV_FEL_TEST)
  static char performance[128];
#endif
  if (!enabled) { sampled = 0; return; }
  if (!sampled || (uint32_t)(now - sampled_at) >= 1000u) {
    memlog_ler(&memory);
#if defined(NV_WEBOS) && defined(NV_FEL_TEST)
    performance_line(performance, sizeof performance, now - sampled_at, sampled);
#endif
    sampled_at = now; sampled = 1;
    if (memory.rss_kib >= 0 && memory.peak_kib >= 0)
      snprintf(line1, sizeof line1, "RAM app (RSS): %.1f MiB | peak: %.1f MiB",
               memory.rss_kib / 1024.0, memory.peak_kib / 1024.0);
    else snprintf(line1, sizeof line1, "RAM app (RSS): unavailable");
    if (memory.available_kib >= 0 && memory.total_kib > 0)
      snprintf(line2, sizeof line2, "System available: %.0f / %.0f MiB",
               memory.available_kib / 1024.0, memory.total_kib / 1024.0);
    else snprintf(line2, sizeof line2, "System available: unavailable");
  }
#if defined(NV_WEBOS) && defined(NV_FEL_TEST)
  TxtLinha lines[3 + VIDEO_FEL_HUD_ROWS];
#else
  TxtLinha lines[2];
#endif
  int count = 2;
  lines[0] = txt_linha(TXT_G19M, line1, 240, 240, 240, 255);
  lines[1] = txt_linha(TXT_G19M, line2, 220, 220, 220, 255);
#if defined(NV_WEBOS) && defined(NV_FEL_TEST)
  lines[count++] = txt_linha(TXT_G19M, performance, 220, 220, 220, 255);
  char fel[VIDEO_FEL_HUD_ROWS][128];
  int rows = video_fel_hud(fel);
  for (int i = 0; i < rows; ++i)
    if (fel[i][0]) lines[count++] = txt_linha(TXT_G19M, fel[i], 220, 220, 220, 255);
#endif
  float width = 32.0f, height = 24.0f;
  for (int i = 0; i < count; ++i) {
    if (width < lines[i].w + 32.0f) width = lines[i].w + 32.0f;
    height += lines[i].h + (i ? 4.0f : 0.0f);
  }
  gfx_cor((GfxRect){40.0f, 124.0f, width, height}, 0.12f, 0, 0, 0, 0.78f);
  float y = 136.0f;
  for (int i = 0; i < count; ++i) {
    txt_desenhar_alpha(lines[i], 56.0f, y, 1.0f);
    y += lines[i].h + 4.0f;
  }
}

#endif
