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
                     const NvPieGlyph *glyphs, unsigned int count, float radius, int pass, int style,
                     unsigned char *rgba, int width, int height, int pitch);

typedef struct NvAndroid15Font NvAndroid15Font;

NvAndroid15Font *nv_android15_font_create(const unsigned char *font, size_t font_size, int size);
void nv_android15_font_destroy(NvAndroid15Font *font);
int nv_android15_glyph_advance(NvAndroid15Font *font, uint16_t glyph);
void nv_android15_glyph_vertical_bounds(NvAndroid15Font *font, uint16_t glyph,
                                        float *top, float *bottom);
int nv_android15_rasterize(const NvAndroid15Font *font, const NvPieGlyph *glyphs, unsigned int count,
                           float radius, int pass, uint32_t fill, uint32_t stroke,
                           unsigned char *rgba, int width, int height, int pitch);

#ifdef __cplusplus
}
#endif
#endif
