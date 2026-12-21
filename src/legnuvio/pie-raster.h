#ifndef NV_PIE_RASTER_H
#define NV_PIE_RASTER_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  uint16_t id;
  float x, y;
} NvPieGlyph;

enum { NV_PIE_FILL, NV_PIE_STROKE, NV_PIE_BOTH };

int nv_pie_rasterize(const unsigned char *font, size_t font_size, int size,
                     const NvPieGlyph *glyphs, unsigned int count, int radius, int pass, int style,
                     unsigned char *rgba, int width, int height, int pitch);

#ifdef __cplusplus
}
#endif
#endif
