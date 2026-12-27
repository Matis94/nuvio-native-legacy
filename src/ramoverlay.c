#ifdef NV_HTTP_BUFFER_DIAG
#include "ramoverlay.h"
#include "memlog.h"
#include "gfx.h"
#include "text.h"
#include <stdio.h>
#if defined(NV_WEBOS) && defined(NV_DV_FEL)
#include "video.h"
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
  HUD_X = 40, HUD_Y = 124, HUD_INSET = 35, HUD_ROW = 27,
  HUD_SECTION = 39, HUD_LABEL = 215, HUD_WIDE = 1480, HUD_COMPACT = 960,
  HUD_GAP = 18, HUD_CARD_PAD = 21, HUD_CARD_LABEL = 132,
  HUD_INNER = HUD_WIDE - 2 * HUD_INSET,
  HUD_CARD = (HUD_INNER - HUD_GAP) / 2,
  HUD_DETAIL_WIDTH = HUD_CARD - 2 * HUD_CARD_PAD - HUD_CARD_LABEL
};

typedef struct {
  char text[4][128];
  unsigned count;
} HudDetail;

typedef struct {
  char picture[64], mode[64], format[64], route[128], layers[64], state[128];
  char audio[80], queued[72];
  HudDetail cards[3][2];
  int fel, dolby, frame_ready;
} PlaybackHud;

static void title(const char *text, float x, float y, TxtEstilo style) {
  txt_desenhar_alpha(txt_linha(style, text, 164, 182, 203, 255), x, y, 1.0f);
}

static void value(const char *text, float x, float y, TxtEstilo style) {
  // Keep changing counters on the shared glyph atlas instead of caching lines.
  txt_glifos(style, text, 230, 239, 249, x, y, 1.0f);
}

static void rule(float x, float y, float width) {
  gfx_cor((GfxRect){x, y, width, 1}, 0, 0.30f, 0.37f, 0.46f, 0.75f);
}

static void section(const char *text, float x, float width, float *y) {
  *y += 9;
  title(text, x, *y, TXT_G16B);
  rule(x + 95, *y + 10, width - 95);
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

static void detail_wrap(HudDetail *out, const char *input, unsigned split_after) {
  char text[192] = "";
  size_t used = 0;
  unsigned field = 1;
  for (const char *start = input; *start; ++field) {
    const char *end = strstr(start, " | ");
    size_t len = end ? (size_t)(end - start) : strlen(start);
    int wrote = snprintf(text + used, sizeof text - used, "%s%.*s",
      field == 1 ? "" : field == split_after + 1 ? "\n" : " · ", (int)len, start);
    if (wrote < 0 || (size_t)wrote >= sizeof text - used) break;
    used += (size_t)wrote;
    if (!end) break;
    start = end + 3;
  }

  for (const char *start = text; *start && out->count < sizeof out->text / sizeof *out->text;) {
    char *line = out->text[out->count++];
    size_t len = strcspn(start, "\n");
    snprintf(line, sizeof out->text[0], "%.*s", (int)len, start);
    fit(line, TXT_G19M, HUD_DETAIL_WIDTH);
    size_t fit_len = strlen(line);
    if (fit_len && fit_len < len && start[fit_len] != ' ') {
      char *space = strrchr(line, ' ');
      if (space && space != line) {
        *space = '\0';
        fit_len = (size_t)(space - line);
      }
    }
    start += fit_len ? fit_len : len;
    start += strspn(start, " \n");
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
  hud->fel = info->fel_active;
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
    const char *audio = codec_name(info->audio);
    size_t len = 0;
    snprintf(hud->audio, sizeof hud->audio, "%s", audio);
    if (info->channels > 0) {
      len = strlen(hud->audio);
      snprintf(hud->audio + len, sizeof hud->audio - len, " · %d ch", info->channels);
    }
    if (info->audio_hz > 0) {
      len = strlen(hud->audio);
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
  } else if (info->buffered > 0) {
    snprintf(hud->queued, sizeof hud->queued, "%.1f s", info->buffered);
  }

  if (!hud->fel) {
    int dolby = !strcasecmp(info->hdr, "DolbyVision") || !strcasecmp(info->hdr, "dolby_vision");
    if (info->dv_profile && (dolby || !info->hdr[0])) {
      const char *sub = info->dv_profile == 8 && info->dv_compatibility == 1 ? ".1" : "";
      hud->dolby = 1;
      const char *detail = "";
      if (info->dv_source_only) detail = " · Source";
      else if (!info->dv_el && (info->dv_compatibility == 1 || !strcmp(info->route, "BUFFERSTREAM")))
        detail = " · Single layer";
      snprintf(hud->mode, sizeof hud->mode, "Profile %d%s%s", info->dv_profile, sub, detail);
    } else if (dolby) {
      hud->dolby = 1;
      snprintf(hud->mode, sizeof hud->mode, "Profile unknown");
    } else {
      snprintf(hud->mode, sizeof hud->mode, "%s", info->hdr);
    }
    snprintf(hud->route, sizeof hud->route, "%s", info->route);
    return;
  }

  snprintf(hud->mode, sizeof hud->mode, "Dolby Vision · Profile 7 · FEL path");
  const char *layers = strstr(info->lines[0], " | ");
  size_t route_len = layers ? (size_t)(layers - info->lines[0]) : strlen(info->lines[0]);
  snprintf(hud->route, sizeof hud->route, "%.*s", (int)route_len, info->lines[0]);
  if (layers) snprintf(hud->layers, sizeof hud->layers, "%.63s", layers + 3);
  snprintf(hud->state, sizeof hud->state, "%s", info->lines[2]);
  hud->frame_ready = !strcmp(hud->state, "Starfish FrameReady");
  fit(hud->state, TXT_G19M, HUD_CARD - 20);
  detail_wrap(&hud->cards[0][0], info->lines[1], 1); // Feed
  detail_wrap(&hud->cards[1][0], info->lines[3], 1); // Decoder
  detail_wrap(&hud->cards[2][0], info->lines[5], 2); // Layer trace
  detail_wrap(&hud->cards[0][1], info->lines[6], 2); // Output
  detail_wrap(&hud->cards[1][1], info->lines[7], 2); // Renderer
  detail_wrap(&hud->cards[2][1], info->lines[8], 1); // YUV
}

static void hud_draw(const PlaybackHud *hud, const char *cpu, const char *ram, const char *avail) {
  static const char *const titles[] = {"Stream & decoder", "Output & renderer"};
  static const char *const labels[][2] = {{"Feed", "Output"}, {"Decoder", "Renderer"}, {"Layer trace", "YUV"}};
  float card_height = 54 + 10;
  float card_rows[3];
  for (size_t i = 0; i < 3; ++i) {
    unsigned left = hud->cards[i][0].count, right = hud->cards[i][1].count;
    unsigned lines = left > right ? left : right;
    card_rows[i] = lines ? 13 + lines * HUD_ROW : 0;
    card_height += card_rows[i];
  }
  float width = hud->fel ? HUD_WIDE : HUD_COMPACT;
  float summary_height = 32 + 2 * HUD_ROW + 10;
  float video_height = hud->fel ? summary_height + card_height :
    HUD_ROW * (!!hud->picture[0] + !!hud->mode[0] + !!hud->format[0] + !!hud->route[0]);
  float height = 20 + 36 + HUD_SECTION + video_height + 18 +
    (HUD_SECTION + HUD_ROW) * (!!hud->audio[0] + !!hud->queued[0]) +
    HUD_SECTION + 3 * HUD_ROW;
  GfxRect frame = {HUD_X, HUD_Y, width, height};
  gfx_cor(frame, 0.05f, 0.055f, 0.077f, 0.111f, 0.92f);
  gfx_anel(frame, 0.05f, 1, 0.38f, 0.45f, 0.54f, 0.8f);
  float x = HUD_X + HUD_INSET, y = HUD_Y + 20;
  float inner = width - 2 * HUD_INSET;
  title("Playback diagnostics", x, y, TXT_G26B);
  y += 36;
  section("VIDEO", x, inner, &y);
  if (hud->fel) {
    float right = x + HUD_CARD + HUD_GAP;
    value(hud->picture, x, y, TXT_G23B);
    value(hud->mode, right, y, TXT_G23B);
    value(hud->route, x, y + 32, TXT_G19M);
    value(hud->layers, right, y + 32, TXT_G19M);
    value(hud->format, x, y + 32 + HUD_ROW, TXT_G19M);
    if (hud->frame_ready)
      gfx_cor((GfxRect){right, y + 32 + HUD_ROW + 7, 9, 9}, 0.5f, 0.41f, 0.84f, 0.63f, 1);
    value(hud->state, right + (hud->frame_ready ? 18 : 0), y + 32 + HUD_ROW, TXT_G19M);
    y += summary_height;
    for (size_t col = 0; col < 2; ++col) {
      float left = col ? right : x;
      GfxRect card = {left, y, HUD_CARD, card_height};
      gfx_cor(card, 0.04f, 0.09f, 0.12f, 0.16f, 0.95f);
      gfx_anel(card, 0.04f, 1, 0.32f, 0.39f, 0.48f, 0.6f);
      left += HUD_CARD_PAD;
      title(titles[col], left, y + 13, TXT_G20B);
      float line_y = y + 48;
      for (size_t i = 0; i < 3; ++i) {
        const HudDetail *detail = &hud->cards[i][col];
        if (!card_rows[i]) continue;
        rule(left, line_y - 4, HUD_CARD - 2 * HUD_CARD_PAD);
        if (detail->count) title(labels[i][col], left, line_y + 5, TXT_G19M);
        for (size_t j = 0; j < detail->count; ++j)
          value(detail->text[j], left + HUD_CARD_LABEL, line_y + 5 + j * HUD_ROW, TXT_G19M);
        line_y += card_rows[i];
      }
    }
    y += card_height;
  } else {
    row("Picture", hud->picture, x, &y);
    row(hud->dolby ? "Dolby Vision" : "HDR", hud->mode, x, &y);
    row("Video format", hud->format, x, &y);
    row("Playback", hud->route, x, &y);
  }

  if (hud->audio[0]) {
    section("AUDIO", x, inner, &y);
    row("Output", hud->audio, x, &y);
  }
  if (hud->queued[0]) {
    section("BUFFER", x, inner, &y);
    row("Queued ahead", hud->queued, x, &y);
  }
  section("SYSTEM", x, inner, &y);
  row("CPU", cpu, x, &y);
  row("App RAM", ram, x, &y);
  row("Available RAM", avail, x, &y);
}
#endif

void ramoverlay_desenhar(uint32_t now, int enabled) {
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
  hud_draw(&hud, performance, line1, line2);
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
