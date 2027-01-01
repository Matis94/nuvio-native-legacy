#ifdef NV_HTTP_BUFFER_DIAG
#include "playback_hud.h"
#include "memlog.h"
#include "gfx.h"
#include "text.h"
#include <stdio.h>
#if defined(NV_WEBOS) && defined(NV_DV_FEL)
#include "video.h"
#include "audioinfo.h"
#include <math.h>
#include <string.h>
#include <strings.h>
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

enum {
  HUD_X = 40, HUD_Y = 106, HUD_MIN_TOP = 40, HUD_BOTTOM = 1060, HUD_BAR_GAP = 16,
  HUD_INSET = 35, HUD_ROW = 27,
  HUD_SECTION = 39, HUD_LABEL = 215, HUD_WIDTH = 960,
  HUD_INNER = HUD_WIDTH - 2 * HUD_INSET,
  HUD_CARD_GAP = 10, HUD_CARD_PAD = 18, HUD_CARD_LABEL = 150,
  HUD_CARD_HEADER = 35, HUD_CARD_BOTTOM = 10, HUD_DETAIL_ROW = 22,
  HUD_DIAGNOSTICS_OFF_HEIGHT = 68,
  HUD_DETAIL_WIDTH = HUD_INNER - 2 * HUD_CARD_PAD - HUD_CARD_LABEL
};

enum {
  FEL_LAYERS, FEL_STATE, FEL_FEED, FEL_DECODER, FEL_TRACE,
  FEL_OUTPUT, FEL_RENDERER, FEL_YUV, FEL_DETAIL_COUNT
};

typedef struct {
  char text[2][160];
  unsigned count;
} HudDetail;

typedef struct {
  char picture[64], mode[64], format[64], route[128];
  char video_rate[48];
  char audio[80], buffered[24], queued[72];
  HudDetail details[FEL_DETAIL_COUNT];
  int fel, dolby, fel_diagnostics;
} PlaybackHud;

static void title(const char *text, float x, float y, TxtEstilo style) {
  txt_desenhar_alpha(txt_linha(style, text, 154, 154, 156, 255), x, y, 1.0f);
}

static void value(const char *text, float x, float y, TxtEstilo style) {
  // Keep changing counters on the shared glyph atlas instead of caching lines.
  txt_glifos(style, text, 236, 236, 236, x, y, 1.0f);
}

static const float hud_line_color[3] = {0.227f, 0.227f, 0.235f};

static void rule(float x, float y, float width) {
  gfx_cor((GfxRect){x, y, width, 1}, 0, hud_line_color[0], hud_line_color[1], hud_line_color[2], 1.0f);
}

static void section(const char *text, float x, float width, float *y) {
  *y += 9;
  title(text, x, *y, TXT_G16B);
  float start = txt_glifos_largura(TXT_G16B, text) + 18;
  rule(x + start, *y + 10, width - start);
  *y += HUD_SECTION - 9;
}

static void row(const char *label, const char *text, float x, float *y) {
  if (!*text) return;
  title(label, x, *y, TXT_G19M);
  value(text, x + HUD_LABEL, *y, TXT_G19M);
  *y += HUD_ROW;
}

static void fit(char *s, TxtEstilo style, float width) {
  size_t len = strlen(s);
  while (len && txt_glifos_largura(style, s) > width) {
    --len;
    while (len && ((unsigned char)s[len] & 0xc0) == 0x80) --len;
    s[len] = '\0';
  }
}

static void detail_wrap(HudDetail *out, const char *input, unsigned rows) {
  char text[192] = "";
  size_t used = 0;
  for (const char *start = input; *start;) {
    const char *end = strstr(start, " | ");
    size_t len = end ? (size_t)(end - start) : strlen(start);
    int wrote = snprintf(text + used, sizeof text - used, "%s%.*s",
      used ? " · " : "", (int)len, start);
    if (wrote < 0 || (size_t)wrote >= sizeof text - used) break;
    used += (size_t)wrote;
    if (!end) break;
    start = end + 3;
  }

  for (const char *start = text; *start && out->count < rows;) {
    char *line = out->text[out->count++];
    size_t len = strlen(start);
    snprintf(line, sizeof out->text[0], "%.159s", start);
    fit(line, TXT_G18M, HUD_DETAIL_WIDTH);
    size_t fit_len = strlen(line);
    if (out->count < rows && fit_len && fit_len < len && start[fit_len] != ' ') {
      char *space = strrchr(line, ' ');
      if (space && space != line) {
        *space = '\0';
        fit_len = (size_t)(space - line);
      }
    }
    start += fit_len ? fit_len : len;
    start += strspn(start, " ");
  }
}

static const char *codec_name(const char *codec) {
  if (!strcasecmp(codec, "hevc") || strstr(codec, "265")) return "HEVC";
  if (!strcasecmp(codec, "h264") || strstr(codec, "264")) return "H.264";
  if (!strcasecmp(codec, "ac3") || !strcasecmp(codec, "A_AC3")) return "AC-3";
  if (!strcasecmp(codec, "eac3") || !strcasecmp(codec, "A_EAC3")) return "E-AC-3";
  return codec;
}

static void hud_sample(PlaybackHud *hud, const VideoHudInfo *info) {
  memset(hud, 0, sizeof *hud);
  hud->fel = info->fel_active && !info->dv_checking;
  hud->fel_diagnostics = info->fel_diagnostics;
  if (info->width > 0 && info->height > 0)
    snprintf(hud->picture, sizeof hud->picture, "%d × %d", info->width, info->height);
  if (info->fps > 0) {
    size_t len = strlen(hud->picture);
    snprintf(hud->picture + len, sizeof hud->picture - len, "%s%.3f fps",
             len ? " · " : "", info->fps);
  }

  const char *codec = codec_name(info->codec);
  if (info->depth > 0)
    snprintf(hud->format, sizeof hud->format, "%s%s%d-bit", codec, *codec ? " · " : "", info->depth);
  else snprintf(hud->format, sizeof hud->format, "%s", codec);

  if (info->audio[0]) {
    const char *audio = audioinfo_codec(info->audio);
    if (!strncmp(audio, "DTS", 3) && !strstr(info->audio, "/eARC")) {
      audioinfo_texto(info->audio, info->channels, 0, hud->audio, sizeof hud->audio);
    } else if (!audioinfo_eac3_atmos_label(info->audio, info->channels, info->audio_atmos,
                                           hud->audio, sizeof hud->audio)) {
      snprintf(hud->audio, sizeof hud->audio, "%s",
               !strcmp(audio, "FLAC") ? audio : codec_name(info->audio));
      if (info->channels > 0) {
        size_t len = strlen(hud->audio);
        snprintf(hud->audio + len, sizeof hud->audio - len, " · %d ch", info->channels);
      }
    }
    if (info->audio_hz > 0) {
      size_t len = strlen(hud->audio);
      snprintf(hud->audio + len, sizeof hud->audio - len, " · %.1f kHz", info->audio_hz / 1000.0);
    }
  }

  if (hud->fel) {
    double audio_ahead, video_ahead;
    if (sscanf(info->lines[4], "SHVC queue A %lfs V %lfs", &audio_ahead, &video_ahead) == 2) {
      if (strstr(info->lines[4], " (preroll)"))
        snprintf(hud->queued, sizeof hud->queued, "Waiting for playback clock");
      else
        snprintf(hud->queued, sizeof hud->queued, "%.1f s audio · %.1f s video",
                 audio_ahead > 0 ? audio_ahead : 0.0, video_ahead > 0 ? video_ahead : 0.0);
    }
  }
  if (info->buffered > 0 && (!hud->fel || info->buffer_estimated))
    snprintf(hud->buffered, sizeof hud->buffered, "%s%.1f s",
             info->buffer_estimated ? "~" : "", info->buffered);

  if (info->video_rate_valid)
    snprintf(hud->video_rate, sizeof hud->video_rate, "%.1f Mb/s%s", info->video_mbps,
             info->video_rate_reported ? " · reported by TV" : "");
  else if (hud->fel || info->width > 0 || info->codec[0])
    snprintf(hud->video_rate, sizeof hud->video_rate, "—");

  if (!hud->fel) {
    int dolby = !strcasecmp(info->hdr, "DolbyVision") || !strcasecmp(info->hdr, "dolby_vision");
    if (info->dv_checking) {
      hud->dolby = 1;
      snprintf(hud->mode, sizeof hud->mode, "—");
    } else if (info->dv_profile && (dolby || !info->hdr[0])) {
      const char *sub = info->dv_profile == 8 && info->dv_compatibility == 1 ? ".1" : "";
      hud->dolby = 1;
      snprintf(hud->mode, sizeof hud->mode, "Profile %d%s", info->dv_profile, sub);
    } else if (dolby) {
      hud->dolby = 1;
      snprintf(hud->mode, sizeof hud->mode, "Profile unknown");
    } else {
      snprintf(hud->mode, sizeof hud->mode, "%s", info->hdr);
    }
    snprintf(hud->route, sizeof hud->route, "%s", info->route);
    return;
  }

  hud->dolby = 1;
  snprintf(hud->mode, sizeof hud->mode, "Profile 7 · FEL");
  const char *layers = strstr(info->lines[0], " | ");
  size_t route_len = layers ? (size_t)(layers - info->lines[0]) : strlen(info->lines[0]);
  snprintf(hud->route, sizeof hud->route, "%.*s", (int)route_len, info->lines[0]);
  if (layers) {
    char text[160];
    if (info->video_rate_valid)
      snprintf(text, sizeof text, "%s · EL %.1f Mb/s", layers + 3, info->fel_el_mbps);
    else
      snprintf(text, sizeof text, "%s · EL —", layers + 3);
    detail_wrap(&hud->details[FEL_LAYERS], text, 1);
  }
  detail_wrap(&hud->details[FEL_STATE], info->lines[2], 1);
  detail_wrap(&hud->details[FEL_FEED], info->lines[1], 2);
  detail_wrap(&hud->details[FEL_DECODER], info->lines[3], 2);
  if (hud->fel_diagnostics) {
    detail_wrap(&hud->details[FEL_TRACE], info->lines[5], 2);
    detail_wrap(&hud->details[FEL_OUTPUT], info->lines[6], 2);
    detail_wrap(&hud->details[FEL_YUV], info->lines[8], 2);
  }
  detail_wrap(&hud->details[FEL_RENDERER], info->lines[7][0] ? info->lines[7] :
              "Dropped frames N/A | Native drop events N/A", 2);
}

static float fel_card_height(const PlaybackHud *hud, size_t first, size_t end) {
  unsigned rows = 0;
  for (size_t i = first; i < end; ++i) rows += hud->details[i].count;
  return HUD_CARD_HEADER + rows * HUD_DETAIL_ROW + HUD_CARD_BOTTOM;
}

static void fel_card_draw(const PlaybackHud *hud, const char *heading,
                          size_t first, size_t end, GfxRect card) {
  static const char *const labels[] = {
    "Layers", "State", "Feed", "Decoder", "Layer trace", "Output", "Renderer", "YUV"
  };
  const float radius = 0.04f;
  gfx_cor(card, radius, 18.0f / 255.0f, 19.0f / 255.0f, 23.0f / 255.0f, 0.88f);
  gfx_anel(card, radius, 1.0f, hud_line_color[0], hud_line_color[1], hud_line_color[2], 1.0f);
  float x = card.x + HUD_CARD_PAD, y = card.y + HUD_CARD_HEADER;
  txt_desenhar_alpha(txt_linha(TXT_G20B, heading, 180, 180, 182, 255), x, card.y + 9, 1.0f);
  for (size_t i = first; i < end; ++i) {
    const HudDetail *detail = &hud->details[i];
    if (!detail->count) continue;
    title(labels[i], x, y, TXT_G18M);
    for (size_t j = 0; j < detail->count; ++j) {
      value(detail->text[j], x + HUD_CARD_LABEL, y, TXT_G18M);
      y += HUD_DETAIL_ROW;
    }
  }
}

static void hud_draw(const PlaybackHud *hud, const char *cpu, const char *ram, const char *avail,
                     float bar_top) {
  float stream_height = fel_card_height(hud, FEL_LAYERS, FEL_OUTPUT);
  float output_height = fel_card_height(hud, FEL_OUTPUT, FEL_DETAIL_COUNT);
  int video_rows = !!hud->picture[0] + !!hud->mode[0] + !!hud->format[0] +
                   !!hud->video_rate[0] + !!hud->route[0];
  int buffer_rows = !!hud->buffered[0] + !!hud->queued[0];
  float height = 20 + 36 + HUD_SECTION + HUD_ROW * video_rows + 18 +
    (HUD_SECTION + HUD_ROW) * !!hud->audio[0] +
    (buffer_rows ? HUD_SECTION + HUD_ROW * buffer_rows : 0) +
    HUD_SECTION + HUD_ROW * (!!*cpu + !!*ram + !!*avail);
  if (hud->fel) {
    height += HUD_SECTION + stream_height + HUD_CARD_GAP + output_height;
    if (!hud->fel_diagnostics) height += HUD_DIAGNOSTICS_OFF_HEIGHT;
  }
  float bottom = HUD_BOTTOM;
  if (bar_top > HUD_MIN_TOP + HUD_BAR_GAP)
    bottom = fminf(bottom, bar_top - HUD_BAR_GAP);
  /* Move the panel up first. Scale only when its rows still won't fit. */
  float scale = fminf(1.0f, (bottom - HUD_MIN_TOP) / height);
  float top = fminf(HUD_Y, bottom - height * scale);
  float previous_scale = gfx_escala();
  gfx_escala_sair(scale);
  GfxRect frame = {HUD_X / scale, top / scale, HUD_WIDTH, height};
  if (hud->fel)
    gfx_cor(frame, 0.05f, 16.0f / 255.0f, 17.0f / 255.0f, 20.0f / 255.0f, 0.92f);
  else
    gfx_cor(frame, 0.05f, 0.067f, 0.075f, 0.094f, 0.92f);
  float x = frame.x + HUD_INSET, y = frame.y + 20;
  title("Playback", x, y, TXT_G26B);
  y += 36;
  section("VIDEO", x, HUD_INNER, &y);
  row("Picture", hud->picture, x, &y);
  row(hud->dolby ? "Dolby Vision" : "HDR", hud->mode, x, &y);
  row("Video format", hud->format, x, &y);
  row("Video bitrate", hud->video_rate, x, &y);
  row("Playback", hud->route, x, &y);

  if (hud->audio[0]) {
    section("AUDIO", x, HUD_INNER, &y);
    row("Output", hud->audio, x, &y);
  }
  if (buffer_rows) {
    section("BUFFER", x, HUD_INNER, &y);
    row("Buffer ahead", hud->buffered, x, &y);
    row("Queued ahead", hud->queued, x, &y);
  }
  section("SYSTEM", x, HUD_INNER, &y);
  row("CPU", cpu, x, &y);
  row("App RAM", ram, x, &y);
  row("Available RAM", avail, x, &y);
  if (hud->fel) {
    section("FEL diagnostics", x, HUD_INNER, &y);
    if (!hud->fel_diagnostics) {
      value("Detailed FEL logging and measurements are off.", x, y, TXT_G19M);
      title("If playback has issues, enable Detailed FEL diagnostics in", x, y + 24, TXT_G18R);
      title("Settings → About and help → Log, then reopen the video.", x, y + 44, TXT_G18R);
      y += HUD_DIAGNOSTICS_OFF_HEIGHT;
    }
    fel_card_draw(hud, "Stream & decoder", FEL_LAYERS, FEL_OUTPUT,
                  (GfxRect){x, y, HUD_INNER, stream_height});
    y += stream_height + HUD_CARD_GAP;
    fel_card_draw(hud, "Output & renderer", FEL_OUTPUT, FEL_DETAIL_COUNT,
                  (GfxRect){x, y, HUD_INNER, output_height});
  }
  gfx_escala_sair(previous_scale);
}
#endif

void playback_hud_desenhar(uint32_t now, int enabled, float bar_top) {
  static int sampled;
  static uint32_t sampled_at;
  static MemlogInfo memory;
  static char line1[128], line2[128];
#if defined(NV_WEBOS) && defined(NV_DV_FEL)
  static char performance[128];
  static PlaybackHud hud;
#endif
  if (!enabled) { sampled = 0; return; }
  if (!sampled || (uint32_t)(now - sampled_at) >= 1000u) {
    memlog_ler(&memory);
#if defined(NV_WEBOS) && defined(NV_DV_FEL)
    performance_line(performance, sizeof performance, now - sampled_at, sampled);
    VideoHudInfo info;
    video_fel_hud(&info);
    hud_sample(&hud, &info);
#endif
    sampled_at = now; sampled = 1;
    if (memory.rss_kib >= 0 && memory.peak_kib >= 0)
      snprintf(line1, sizeof line1, "%.1f MiB · Peak %.1f MiB",
               memory.rss_kib / 1024.0, memory.peak_kib / 1024.0);
    else snprintf(line1, sizeof line1, "Unavailable");
    if (memory.available_kib >= 0 && memory.total_kib > 0)
      snprintf(line2, sizeof line2, "%.0f / %.0f MiB",
               memory.available_kib / 1024.0, memory.total_kib / 1024.0);
    else snprintf(line2, sizeof line2, "Unavailable");
  }
#if defined(NV_WEBOS) && defined(NV_DV_FEL)
  hud_draw(&hud, performance, line1, line2, bar_top);
#else
  (void)bar_top;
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
