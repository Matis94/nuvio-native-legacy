#include "webos_bx_bars.h"

#ifdef NV_WEBOS_BX_OPAQUE_BARS
#include "avisos.h"
#include "webosver.h"
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// The LG SDK does not expose Wayland headers. Use the same client library
// already loaded by SDL, and only version 1 of these core interfaces.
struct wl_display;
struct wl_event_queue;
struct wl_interface;
struct wl_proxy;
enum {
  DISPLAY_SYNC = 0,
  DISPLAY_GET_REGISTRY = 1,
  REGISTRY_BIND = 0,
  COMPOSITOR_CREATE_REGION = 1,
  REGION_DESTROY = 0,
  REGION_ADD = 1,
  SURFACE_SET_OPAQUE_REGION = 4,
};
static struct wl_proxy *surface, *compositor;
static const struct wl_interface *compositor_iface, *region_iface;
static void (*marshal)(struct wl_proxy *, uint32_t, ...);
static struct wl_proxy *(*create_proxy)(struct wl_proxy *, const struct wl_interface *);
static void (*destroy_proxy)(struct wl_proxy *);
static void (*set_queue)(struct wl_proxy *, struct wl_event_queue *);
static float wanted_top, wanted_bottom;  // normalized distances from the top of the surface
static int marked, applied_width, applied_height, applied_top, applied_bottom;

static int is_bx(const char *model) {
  return strlen(model) >= 8 && !strncmp(model, "OLED", 4) &&
         model[4] >= '0' && model[4] <= '9' && model[5] >= '0' && model[5] <= '9' &&
         !strncmp(model + 6, "BX", 2);
}

static void registry_global(void *data, struct wl_proxy *registry, uint32_t name,
                            const char *interface, uint32_t version) {
  (void)data;
  if (!compositor && version >= 1 && !strcmp(interface, "wl_compositor")) {
    compositor = create_proxy(registry, compositor_iface);
    if (compositor) {
      set_queue(compositor, NULL);
      marshal(registry, REGISTRY_BIND, name, interface, 1u, compositor);
    }
  }
}

static void registry_remove(void *data, struct wl_proxy *registry, uint32_t name) {
  (void)data; (void)registry; (void)name;
}

static void sync_done(void *data, struct wl_proxy *callback, uint32_t serial) {
  (void)callback; (void)serial;
  *(int *)data = 1;
}

void webos_bx_bars_init(void *library, void *display_handle, void *surface_handle) {
  struct wl_display *display = display_handle;
  char model[64], info[256];
  if (!library || !display || !surface_handle || nv_webos_major() != 5) return;
  avisos_tv_linha(info, sizeof info, model, sizeof model);
  if (!is_bx(model)) return;

  struct wl_event_queue *(*create_queue)(struct wl_display *) = dlsym(library, "wl_display_create_queue");
  void (*destroy_queue)(struct wl_event_queue *) = dlsym(library, "wl_event_queue_destroy");
  int (*dispatch)(struct wl_display *, struct wl_event_queue *) = dlsym(library, "wl_display_dispatch_queue");
  set_queue = dlsym(library, "wl_proxy_set_queue");
  int (*listen)(struct wl_proxy *, void (**)(void), void *) = dlsym(library, "wl_proxy_add_listener");
  const struct wl_interface *registry_iface = dlsym(library, "wl_registry_interface");
  const struct wl_interface *callback_iface = dlsym(library, "wl_callback_interface");
  compositor_iface = dlsym(library, "wl_compositor_interface");
  region_iface = dlsym(library, "wl_region_interface");
  marshal = dlsym(library, "wl_proxy_marshal");
  create_proxy = dlsym(library, "wl_proxy_create");
  destroy_proxy = dlsym(library, "wl_proxy_destroy");
  if (!create_queue || !destroy_queue || !dispatch || !set_queue || !listen || !registry_iface || !callback_iface ||
      !compositor_iface || !region_iface || !marshal || !create_proxy || !destroy_proxy) {
    puts("[bx-bars] Wayland region API unavailable");
    return;
  }

  // Use the Wayland 1.3 client API on the BX. Assign both proxies to a private
  // queue before sending their requests, so discovery never dispatches SDL's events.
  struct wl_proxy *display_proxy = display_handle;
  struct wl_event_queue *queue = create_queue(display);
  struct wl_proxy *registry = queue ? create_proxy(display_proxy, registry_iface) : NULL;
  struct wl_proxy *callback = registry ? create_proxy(display_proxy, callback_iface) : NULL;
  static const struct {
    void (*global)(void *, struct wl_proxy *, uint32_t, const char *, uint32_t);
    void (*remove)(void *, struct wl_proxy *, uint32_t);
  } listener = { registry_global, registry_remove };
  static const struct {
    void (*done)(void *, struct wl_proxy *, uint32_t);
  } sync_listener = { sync_done };
  int ready = 0;
  if (callback) {
    set_queue(registry, queue);
    set_queue(callback, queue);
    if (!listen(registry, (void (**)(void))&listener, NULL) &&
        !listen(callback, (void (**)(void))&sync_listener, &ready)) {
      marshal(display_proxy, DISPLAY_GET_REGISTRY, registry);
      marshal(display_proxy, DISPLAY_SYNC, callback);
      while (!ready && dispatch(display, queue) >= 0) { }
    }
  }
  if (ready && compositor) {
    surface = surface_handle;
    printf("[bx-bars] opaque letterbox test ready model=%s webos=5\n", model);
  } else {
    webos_bx_bars_shutdown();
    puts("[bx-bars] Wayland compositor not available");
  }
  if (callback) destroy_proxy(callback);
  if (registry) destroy_proxy(registry);
  if (queue) destroy_queue(queue);
  fflush(stdout);
}

void webos_bx_bars_mark(float picture_top, float picture_bottom) {
  wanted_top = picture_top;
  wanted_bottom = picture_bottom;
  marked = 1;
}

void webos_bx_bars_present(SDL_Window *window) {
  int width = 0, height = 0, top = 0, bottom = 0;
  if (!surface) return;
  if (marked) SDL_GetWindowSize(window, &width, &height);
  marked = 0;
  if (width > 0 && height > 0 && width * 9 == height * 16 &&
      wanted_top > 0.f && wanted_bottom < 1.f && wanted_top < wanted_bottom) {
    top = (int)floorf(wanted_top * height);
    bottom = (int)ceilf(wanted_bottom * height);
    if (top > 0 && bottom < height) {
      if (width == applied_width && height == applied_height && top == applied_top && bottom == applied_bottom) return;
      struct wl_proxy *region = create_proxy(compositor, region_iface);
      if (region) {
        marshal(compositor, COMPOSITOR_CREATE_REGION, region);
        marshal(region, REGION_ADD, 0, 0, width, top);
        marshal(region, REGION_ADD, 0, bottom, width, height - bottom);
        marshal(surface, SURFACE_SET_OPAQUE_REGION, region);
        marshal(region, REGION_DESTROY);
        destroy_proxy(region);
        applied_width = width; applied_height = height; applied_top = top; applied_bottom = bottom;
        printf("[bx-bars] opaque top=%d bottomY=%d window=%dx%d\n", top, bottom, width, height);
        fflush(stdout);
        return;
      }
      puts("[bx-bars] cannot create opaque region; disabling test");
      webos_bx_bars_shutdown();
      return;
    }
  }
  if (applied_width) {
    marshal(surface, SURFACE_SET_OPAQUE_REGION, NULL);
    applied_width = 0;
    puts("[bx-bars] opaque region cleared");
    fflush(stdout);
  }
}

void webos_bx_bars_shutdown(void) {
  if (surface && applied_width) marshal(surface, SURFACE_SET_OPAQUE_REGION, NULL);
  if (compositor) destroy_proxy(compositor);
  surface = compositor = NULL;
  marked = applied_width = 0;
}
#endif
