#ifndef NV_LEGBORDAMASCARA_H
#define NV_LEGBORDAMASCARA_H

#include <math.h>
#include <stddef.h>

static inline float leg_borda_grossa_deslocamento(float tamanho) {
  return fmaxf(2.0f, 2.5f * (tamanho / 48.0f));
}

static inline int leg_borda_grossa_margem(float deslocamento) {
  return (int)ceilf(deslocamento) + 1;
}

/* The destination alpha starts clear. Pixel steps are 1 for an alpha mask
 * and 4 when src and dst point to the alpha channel of RGBA surfaces. */
static inline void leg_borda_grossa_mascara(const unsigned char *src, int w, int h, int stride,
                                           unsigned char *dst, int pitch, int passo, float d) {
  int m = leg_borda_grossa_margem(d);
  for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
    if (!dx && !dy) continue;
    float ox = dx * d, oy = dy * d;
    int ix = (int)floorf(ox), iy = (int)floorf(oy);
    float fx = ox - ix, fy = oy - iy;
    for (int y = 0; y <= h; y++) {
      const unsigned char *a = y < h ? src + (size_t)y * stride : NULL;
      const unsigned char *b = y > 0 ? src + (size_t)(y - 1) * stride : NULL;
      unsigned char *linha = dst + (size_t)(m + iy + y) * pitch + (m + ix) * passo;
      for (int x = 0; x <= w; x++) {
        int k = x * passo;
        float right = x < w ? (a ? a[k] * (1.0f - fy) : 0.0f) + (b ? b[k] * fy : 0.0f) : 0.0f;
        float left = x > 0 ? (a ? a[k - passo] * (1.0f - fy) : 0.0f) + (b ? b[k - passo] * fy : 0.0f) : 0.0f;
        unsigned alpha = (unsigned)(0.92f * (right * (1.0f - fx) + left * fx) + 0.5f);
        unsigned char *q = linha + k;
        *q += (unsigned char)(((255 - *q) * alpha + 127) / 255);
      }
    }
  }
}

#endif
