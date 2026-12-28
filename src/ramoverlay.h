#ifndef NV_RAMOVERLAY_H
#define NV_RAMOVERLAY_H
#include <stdint.h>

/* Render-thread only. bar_top is the reserved seek-bar position in screen coordinates. */
void ramoverlay_desenhar(uint32_t now, int enabled, float bar_top);
#endif
