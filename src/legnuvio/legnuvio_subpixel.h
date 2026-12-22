#ifndef NV_LEGNUVIO_SUBPIXEL_H
#define NV_LEGNUVIO_SUBPIXEL_H

#include <SDL2/SDL.h>
#include <stddef.h>

typedef enum {
  LEGNUVIO_FONTE_NENHUMA,
  LEGNUVIO_FONTE_COREANA,
  LEGNUVIO_FONTE_DEVANAGARI,
  LEGNUVIO_FONTE_SUPLEMENTAR_N
} LegNuvioFonte;

enum { LEGNUVIO_NEGRITO = 1, LEGNUVIO_ITALICO = 2 };

LegNuvioFonte legnuvio_subpixel_fonte_suplementar(const char *texto);
void legnuvio_subpixel_fonte_principal(const unsigned char *dados, size_t tam);
int legnuvio_subpixel_largura(const unsigned char *dados, size_t tam, int corpo, const char *texto, int estilo);
SDL_Surface *legnuvio_subpixel_render(const unsigned char *dados, size_t tam, int corpo,
                                     const char *texto, SDL_Color cor, int altura, int asc,
                                     float raio, int estilo);
// A single premultiplied RGBA texture for regular Roboto, including its outline.
SDL_Surface *legnuvio_subpixel_compor(const unsigned char *dados, size_t tam, int corpo,
                                     const char *texto, float raio, Uint32 frente, Uint32 borda,
                                     int *base, int *passo);
void legnuvio_subpixel_fechar(void);

int legnuvio_pie_compor(const unsigned char *dados, size_t tam, int corpo, const char *texto,
                       int asc, float raio, unsigned char *rgba, int largura, int altura, int pitch);

#endif
