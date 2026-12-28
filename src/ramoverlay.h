#ifndef NV_RAMOVERLAY_H
#define NV_RAMOVERLAY_H
#include <stdint.h>

/* Render-thread only. bar_top is in screen coordinates, or 0 when hidden. */
void ramoverlay_desenhar(uint32_t now, int enabled, float bar_top);
#endif
