#include "webos_bx_bars.h"

#ifdef NV_WEBOS_BX_BAR_DAMAGE
#include "avisos.h"
#include "webosver.h"
#include <SDL2/SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// wl_surface.damage is available on Wayland v1 and uses surface coordinates.
enum { SURFACE_DAMAGE = 2 };
static void *surface;
static void (*marshal)(void *, unsigned, ...);
static float wanted_bottom;
static int logged_width, logged_height, logged_bottom;
static Uint32 last_report;
static unsigned requests;

static int is_bx(const char *model) {
  return strlen(model) >= 8 && !strncmp(model, "OLED", 4) &&
         model[4] >= '0' && model[4] <= '9' && model[5] >= '0' && model[5] <= '9' &&
         !strncmp(model + 6, "BX", 2);
}

void webos_bx_bars_init(void (*wayland_marshal)(void *, unsigned, ...), void *surface_handle) {
  char model[64], info[256];
  if (!wayland_marshal || !surface_handle || nv_webos_major() != 5) return;
  avisos_tv_linha(info, sizeof info, model, sizeof model);
  if (!is_bx(model)) return;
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
