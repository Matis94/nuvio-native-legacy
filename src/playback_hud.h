#ifndef NV_PLAYBACK_HUD_H
#define NV_PLAYBACK_HUD_H
#include <stdint.h>

/* Render-thread only. bar_top is the reserved seek-bar position in screen coordinates. */
void playback_hud_desenhar(uint32_t now, int enabled, float bar_top);
#endif
