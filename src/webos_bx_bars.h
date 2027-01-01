#ifndef NV_WEBOS_BX_BARS_H
#define NV_WEBOS_BX_BARS_H

#ifdef NV_SUBTITLE_FB_MARKERS
int webos_bx_bars_supported(void);
#endif

#ifdef NV_WEBOS_BX_BAR_DAMAGE
struct SDL_Window;
void webos_bx_bars_init(void (*marshal)(void *, unsigned, ...), void *surface);
int webos_bx_bars_enabled(void);
void webos_bx_bars_mark(float picture_bottom);
void webos_bx_bars_present(struct SDL_Window *window);
void webos_bx_bars_shutdown(void);
#endif

#endif
