#ifndef NV_WEBOS_BX_BARS_H
#define NV_WEBOS_BX_BARS_H

#ifdef NV_WEBOS_BX_OPAQUE_BARS
struct SDL_Window;
void webos_bx_bars_init(void *library, void *display, void *surface);
void webos_bx_bars_mark(float picture_top, float picture_bottom);
void webos_bx_bars_present(struct SDL_Window *window);
void webos_bx_bars_shutdown(void);
#endif

#endif
