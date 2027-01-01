#include "webos_bx_bars.h"

#if defined(NV_WEBOS_BX_BAR_DAMAGE) || defined(NV_SUBTITLE_FB_MARKERS)
#include "avisos.h"
#include "webosver.h"
#include <string.h>

static int bx_webos5_model(char *model, size_t capacity) {
  if (nv_webos_major() != 5) return 0;
  char info[256];
  avisos_tv_linha(info, sizeof info, model, capacity);
  return strlen(model) >= 8 && !strncmp(model, "OLED", 4) &&
         model[4] >= '0' && model[4] <= '9' && model[5] >= '0' && model[5] <= '9' &&
         !strncmp(model + 6, "BX", 2);
}

#ifdef NV_SUBTITLE_FB_MARKERS
int webos_bx_bars_supported(void) {
  static int supported = -1;
  if (supported < 0) {
    char model[64];
    supported = bx_webos5_model(model, sizeof model);
  }
  return supported;
}
#endif
#endif

#ifdef NV_WEBOS_BX_BAR_DAMAGE
#include <SDL2/SDL.h>
#include <math.h>
#include <stdio.h>

// wl_surface.damage is available on Wayland v1 and uses surface coordinates.
enum { SURFACE_DAMAGE = 2 };
static void *surface;
static void (*marshal)(void *, unsigned, ...);
static float wanted_bottom;
static int logged_width, logged_height, logged_bottom;
static Uint32 last_report;
static unsigned requests;

void webos_bx_bars_init(void (*wayland_marshal)(void *, unsigned, ...), void *surface_handle) {
  char model[64];
  if (!wayland_marshal || !surface_handle || !bx_webos5_model(model, sizeof model)) return;
  surface = surface_handle;
  marshal = wayland_marshal;
  printf("[bx-bars] damage test ready model=%s webos=5\n", model);
  fflush(stdout);
}

int webos_bx_bars_enabled(void) {
  return surface != NULL;
}

void webos_bx_bars_mark(float picture_bottom) {
  wanted_bottom = picture_bottom;
}

void webos_bx_bars_present(SDL_Window *window) {
  if (!surface) return;
  float fraction = wanted_bottom;
  wanted_bottom = 0.f;
  int width = 0, height = 0;
  if (fraction > 0.f && fraction < 1.f) SDL_GetWindowSize(window, &width, &height);
  int bottom = (int)ceilf(fraction * height);
  if (width <= 0 || bottom <= 0 || bottom >= height || width * 9 != height * 16) {
    logged_width = 0;
    requests = 0;
    return;
  }

  // This request joins the pending state committed by the ensuing SDL swap.
  marshal(surface, SURFACE_DAMAGE, 0, bottom, width, height - bottom);
  requests++;
  Uint32 now = SDL_GetTicks();
  if (width != logged_width || height != logged_height || bottom != logged_bottom ||
      now - last_report >= 10000) {
    printf("[bx-bars] damage x=0 y=%d width=%d height=%d window=%dx%d requests=%u tick=%u\n",
           bottom, width, height - bottom, width, height, requests, now);
    fflush(stdout);
    logged_width = width;
    logged_height = height;
    logged_bottom = bottom;
    last_report = now;
  }
}

void webos_bx_bars_shutdown(void) {
  surface = NULL;
  wanted_bottom = 0.f;
  logged_width = 0;
  requests = 0;
}
#endif
