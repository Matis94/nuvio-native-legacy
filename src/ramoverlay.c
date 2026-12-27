#ifdef NV_HTTP_BUFFER_DIAG
#include "ramoverlay.h"
#include "memlog.h"
#include "gfx.h"
#include "text.h"
#include <stdio.h>
#if defined(NV_WEBOS) && defined(NV_DV_FEL)
#include "video.h"
#include "ajustes.h"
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

static void performance_line(char *out, size_t cap, uint32_t elapsed, int sampled) {
  static CpuSample prev;
  CpuSample cpu = cpu_sample();
  char app[20] = "n/a", tv[20] = "n/a";
  if (sampled && elapsed && prev.app_ms >= 0 && cpu.app_ms >= prev.app_ms)
    snprintf(app, sizeof app, "%.0f%%", (cpu.app_ms - prev.app_ms) * 100 / elapsed);
  if (sampled && prev.total && cpu.total > prev.total && cpu.idle >= prev.idle &&
      cpu.idle - prev.idle <= cpu.total - prev.total) {
    double idle = (double)(cpu.idle - prev.idle) / (cpu.total - prev.total);
    snprintf(tv, sizeof tv, "%.0f%%", (1.0 - idle) * 100);
  }
  prev = cpu;
  snprintf(out, cap, "App %s · TV %s", app, tv);
}

enum { HUD_LABEL = 172, HUD_VALUE = 780, HUD_ROW = 25 };

static void title(const char *text, float x, float y, TxtEstilo style) {
  txt_desenhar_alpha(txt_linha(style, text, 164, 182, 203, 255), x, y, 1.0f);
}

static void section(const char *text, float *y) {
  *y += 10;
  title(text, 60, *y, TXT_G19M);
  gfx_cor((GfxRect){232, *y + 11, HUD_VALUE, 1}, 0, 0.30f, 0.37f, 0.46f, 0.75f);
  *y += HUD_ROW;
}

static void row(const char *label, const char *value, float *y) {
  if (!*value) return;
  title(label, 60, *y, TXT_G19M);
  // Dynamic values reuse individual glyphs so each sample does not retain
  // a new text texture in the shared line cache.
  txt_glifos(TXT_G19M, value, 230, 239, 249, 60 + HUD_LABEL, *y, 1.0f);
  *y += HUD_ROW;
}

static void fit(char *s) {
  size_t len = strlen(s);
  while (len && txt_glifos_largura(TXT_G19M, s) > HUD_VALUE) {
    --len;
    while (len && ((unsigned char)s[len] & 0xc0) == 0x80) --len;
    s[len] = '\0';
  }
}

static void hud_draw(const VideoHudInfo *info, const char *cpu, const char *ram, const char *avail) {
  static const char *const labels[] = {"Dolby Vision","Feed","State","Decoder",NULL,"Layer trace","Output","Renderer","YUV"};
  int count = 0;
  char resolution[48], audio[80] = "", queued[72] = "";
  double fps = info->fps_den ? (double)info->fps_num / info->fps_den : 0;
  if (fps > 0) snprintf(resolution, sizeof resolution, "%d × %d · %.3f fps", info->width, info->height, fps);
  else snprintf(resolution, sizeof resolution, "%d × %d", info->width, info->height);
  if (info->audio[0])
    snprintf(audio, sizeof audio, "%s · %d ch · %.1f kHz", info->audio, info->channels, info->audio_hz / 1000.0);
  double ahead_audio, ahead_video;
  if (sscanf(info->lines[4], "SHVC queue A %lfs V %lfs", &ahead_audio, &ahead_video) == 2)
    snprintf(queued, sizeof queued, "%.1f s audio · %.1f s video", ahead_audio, ahead_video);
  for (size_t i = 0; i < sizeof labels / sizeof *labels; ++i)
    if (labels[i] && info->lines[i][0]) ++count;
  float height = 60.0f + (10 + HUD_ROW) * (2 + !!audio[0] + !!queued[0]) +
                 HUD_ROW * (4 + count + !!audio[0] + !!queued[0]);
  GfxRect frame = {40, 124, 1012, height};
  gfx_cor(frame, 0.05f, 0.055f, 0.077f, 0.111f, 0.92f);
  gfx_anel(frame, 0.05f, 1, 0.38f, 0.45f, 0.54f, 0.8f);
  float y = 142;
  title("Playback diagnostics", 60, y, TXT_G26B);
  if (ajustes_ram_verde()) title("Green button", 905, y + 3, TXT_G19M);
  y += 34;
  section("VIDEO", &y);
  row("Resolution", resolution, &y);
  for (size_t i = 0; i < sizeof labels / sizeof *labels; ++i)
    if (labels[i]) row(labels[i], info->lines[i], &y);
  if (audio[0]) {
    section("AUDIO", &y);
    row("Format", audio, &y);
  }
  if (queued[0]) {
    section("BUFFER", &y);
    row("Queued ahead", queued, &y);
  }
  section("SYSTEM", &y);
  row("CPU", cpu, &y);
  row("App RAM", ram, &y);
  row("Available RAM", avail, &y);
}
#endif

void ramoverlay_desenhar(uint32_t now, int enabled) {
  static int sampled;
  static uint32_t sampled_at;
  static MemlogInfo memory;
  static char line1[128], line2[128];
#if defined(NV_WEBOS) && defined(NV_DV_FEL)
  static char performance[128];
  static VideoHudInfo info;
#endif
  if (!enabled) { sampled = 0; return; }
  if (!sampled || (uint32_t)(now - sampled_at) >= 1000u) {
    memlog_ler(&memory);
#if defined(NV_WEBOS) && defined(NV_DV_FEL)
    performance_line(performance, sizeof performance, now - sampled_at, sampled);
    video_fel_hud(&info);
    for (int i = 0; i < VIDEO_FEL_HUD_ROWS; ++i) fit(info.lines[i]);
#endif
    sampled_at = now; sampled = 1;
    if (memory.rss_kib >= 0 && memory.peak_kib >= 0)
      snprintf(line1, sizeof line1, "%.1f MiB · Peak %.1f MiB",
               memory.rss_kib / 1024.0, memory.peak_kib / 1024.0);
    else snprintf(line1, sizeof line1, "RAM app (RSS): unavailable");
    if (memory.available_kib >= 0 && memory.total_kib > 0)
      snprintf(line2, sizeof line2, "%.0f / %.0f MiB",
               memory.available_kib / 1024.0, memory.total_kib / 1024.0);
    else snprintf(line2, sizeof line2, "System available: unavailable");
  }
#if defined(NV_WEBOS) && defined(NV_DV_FEL)
  hud_draw(&info, performance, line1, line2);
#else
  TxtLinha lines[2];
  int count = 2;
  lines[0] = txt_linha(TXT_G19M, line1, 240, 240, 240, 255);
  lines[1] = txt_linha(TXT_G19M, line2, 220, 220, 220, 255);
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
#endif
}

#endif
