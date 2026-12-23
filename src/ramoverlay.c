#ifdef NV_HTTP_BUFFER_DIAG
#include "ramoverlay.h"
#include "memlog.h"
#include "gfx.h"
#include "text.h"
#if defined(NV_WEBOS) && defined(NV_FEL_TEST)
#include "video.h"
#endif
#include <stdio.h>

void ramoverlay_desenhar(uint32_t now, int enabled) {
  static int sampled;
  static uint32_t sampled_at;
  static MemlogInfo memory;
  static char line1[128], line2[128];
  if (!enabled) { sampled = 0; return; }
  if (!sampled || (uint32_t)(now - sampled_at) >= 1000u) {
    memlog_ler(&memory);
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
  TxtLinha lines[5];
  int count = 2;
  lines[0] = txt_linha(TXT_G19M, line1, 240, 240, 240, 255);
  lines[1] = txt_linha(TXT_G19M, line2, 220, 220, 220, 255);
#if defined(NV_WEBOS) && defined(NV_FEL_TEST)
  char fel[3][128];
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
