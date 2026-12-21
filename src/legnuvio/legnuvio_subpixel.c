#include "legnuvio_subpixel.h"
#include "sdlcompat.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb.h>
#include <hb-ft.h>
#include <hb-ot.h>
#include <string.h>

#include "pie-raster.h"

#define NV_UNIDADES_PX 64
#define NV_FASE_GLIFO 16
#define NV_FOLGA_GLIFO 2

// Font state private to the Outline (Nuvio) renderer.
static struct {
  FT_Library ft;
  FT_Face face;
  hb_font_t *hb;
  const unsigned char *dados;
  size_t tam;
  int corpo;
} nuvio;

// Only the advance is retained; the caller owns the font data.
static unsigned int espacoPrincipalUnidades;
static unsigned int espacoPrincipalEm;

void legnuvio_subpixel_fonte_principal(const unsigned char *dados, size_t tam) {
  espacoPrincipalUnidades = 0;
  espacoPrincipalEm = 0;
  if (!dados || !tam) return;
  hb_blob_t *blob = hb_blob_create((const char *)dados, tam, HB_MEMORY_MODE_READONLY, NULL, NULL);
  hb_face_t *face = hb_face_create(blob, 0);
  hb_font_t *fonte = hb_font_create(face);
  hb_ot_font_set_funcs(fonte);
  hb_codepoint_t espaco;
  if (hb_font_get_nominal_glyph(fonte, ' ', &espaco)) {
    hb_position_t avanco = hb_font_get_glyph_h_advance(fonte, espaco);
    if (avanco > 0) {
      espacoPrincipalUnidades = (unsigned int)avanco;
      espacoPrincipalEm = hb_face_get_upem(face);
    }
  }
  hb_font_destroy(fonte);
  hb_face_destroy(face);
  hb_blob_destroy(blob);
}

void legnuvio_subpixel_fechar(void) {
  if (nuvio.hb) hb_font_destroy(nuvio.hb);
  if (nuvio.face) FT_Done_Face(nuvio.face);
  if (nuvio.ft) FT_Done_FreeType(nuvio.ft);
  memset(&nuvio, 0, sizeof nuvio);
}

static int abrirFace(const unsigned char *dados, size_t tam, int corpo) {
  if (!dados || !tam || corpo < 1) return 0;
  if (nuvio.dados != dados || nuvio.tam != tam) {
    legnuvio_subpixel_fechar();
    // The bundled collection is Noto CJK. Face 1 is its Korean variant.
    int indice = tam >= 4 && memcmp(dados, "ttcf", 4) == 0 ? 1 : 0;
    if (FT_Init_FreeType(&nuvio.ft) ||
        FT_New_Memory_Face(nuvio.ft, dados, (FT_Long)tam, indice, &nuvio.face)) {
      legnuvio_subpixel_fechar();
      return 0;
    }
    nuvio.dados = dados;
    nuvio.tam = tam;
  }
  if (nuvio.corpo == corpo && nuvio.hb) return 1;
  if (FT_Set_Pixel_Sizes(nuvio.face, 0, (FT_UInt)corpo)) return 0;
  if (!nuvio.hb) nuvio.hb = hb_ft_font_create_referenced(nuvio.face);
  else hb_ft_font_changed(nuvio.hb);
  hb_ft_font_set_load_flags(nuvio.hb, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP);
  nuvio.corpo = corpo;
  return 1;
}

static FT_Pos arredondarAvanco(hb_position_t avanco) {
  return ((avanco + NV_UNIDADES_PX / 2) / NV_UNIDADES_PX) * NV_UNIDADES_PX;
}

static hb_script_t escritaSuplementar(hb_buffer_t *buffer) {
  unsigned int n;
  const hb_glyph_info_t *chars = hb_buffer_get_glyph_infos(buffer, &n);
  hb_unicode_funcs_t *unicode = hb_buffer_get_unicode_funcs(buffer);
  hb_script_t escrita = HB_SCRIPT_INVALID;
  for (unsigned int i = 0; i < n; i++) {
    hb_script_t atual = hb_unicode_script(unicode, chars[i].codepoint);
    if (atual == HB_SCRIPT_HANGUL || atual == HB_SCRIPT_DEVANAGARI) {
      if (escrita != HB_SCRIPT_INVALID && escrita != atual) return HB_SCRIPT_INVALID;
      escrita = atual;
    }
  }
  return escrita;
}

LegNuvioFonte legnuvio_subpixel_fonte_suplementar(const char *texto) {
  if (!texto || !*texto) return LEGNUVIO_FONTE_NENHUMA;
  hb_buffer_t *buffer = hb_buffer_create();
  hb_buffer_add_utf8(buffer, texto, -1, 0, -1);
  hb_script_t escrita = escritaSuplementar(buffer);
  hb_buffer_destroy(buffer);
  if (escrita == HB_SCRIPT_HANGUL) return LEGNUVIO_FONTE_COREANA;
  if (escrita == HB_SCRIPT_DEVANAGARI) return LEGNUVIO_FONTE_DEVANAGARI;
  return LEGNUVIO_FONTE_NENHUMA;
}

static hb_buffer_t *moldar(const unsigned char *dados, size_t tam, int corpo,
                            const char *texto, int estilo, FT_Pos *avanco, int *largura) {
  if (!texto || !*texto || !abrirFace(dados, tam, corpo)) return NULL;
  hb_buffer_t *buffer = hb_buffer_create();
  hb_buffer_add_utf8(buffer, texto, -1, 0, -1);
  hb_script_t suplementar = escritaSuplementar(buffer);
  if (suplementar != HB_SCRIPT_INVALID) {
    hb_buffer_set_script(buffer, suplementar);
    // The reference uses the neutral CJK forms for the Hangul fallback run.
    hb_buffer_set_language(buffer, hb_language_from_string(
        suplementar == HB_SCRIPT_HANGUL ? "und" : "hi", -1));
  }
  hb_buffer_guess_segment_properties(buffer);
  if (hb_buffer_get_direction(buffer) != HB_DIRECTION_LTR ||
      (suplementar == HB_SCRIPT_INVALID && hb_buffer_get_script(buffer) != HB_SCRIPT_LATIN)) {
    hb_buffer_destroy(buffer);
    return NULL;
  }

  hb_shape(nuvio.hb, buffer, NULL, 0);
  unsigned int n;
  const hb_glyph_info_t *glifos = hb_buffer_get_glyph_infos(buffer, &n);
  hb_glyph_position_t *posicoes = hb_buffer_get_glyph_positions(buffer, NULL);
  hb_position_t espacoPrincipal = 0;
  if (suplementar == HB_SCRIPT_HANGUL && espacoPrincipalEm) {
    // Android's default font supplies the spacing for U+0020 between Hangul words.
    unsigned long unidades = (unsigned long)espacoPrincipalUnidades * corpo * NV_UNIDADES_PX;
    espacoPrincipal = (hb_position_t)((unidades + espacoPrincipalEm / 2) / espacoPrincipalEm);
  }
  *avanco = 0;
  for (unsigned int i = 0; i < n; i++) {
    if (!glifos[i].codepoint) {
      hb_buffer_destroy(buffer);
      return NULL;
    }
    if (espacoPrincipal && posicoes[i].x_advance > 0 && texto[glifos[i].cluster] == ' ')
      posicoes[i].x_advance = espacoPrincipal;
    // Keep mark offsets from HarfBuzz; snap only the horizontal advances.
    posicoes[i].x_advance = arredondarAvanco(posicoes[i].x_advance);
    *avanco += posicoes[i].x_advance;
  }
  if (*avanco < 1) {
    hb_buffer_destroy(buffer);
    return NULL;
  }
  // Keep the centered run anchored to a whole pixel when the viewport is even.
  int folga = NV_FOLGA_GLIFO;
  if (estilo & LEGNUVIO_ITALICO) folga += (corpo + 3) / 4;
  if (estilo & LEGNUVIO_NEGRITO) folga += (corpo + 31) / 32;
  *largura = (int)((*avanco + 2 * NV_UNIDADES_PX - 1) / (2 * NV_UNIDADES_PX)) * 2 + 2 * folga;
  return buffer;
}

int legnuvio_subpixel_largura(const unsigned char *dados, size_t tam, int corpo, const char *texto, int estilo) {
  FT_Pos avanco;
  int largura;
  hb_buffer_t *buffer = moldar(dados, tam, corpo, texto, estilo, &avanco, &largura);
  if (!buffer) return 0;
  hb_buffer_destroy(buffer);
  return largura;
}

static FT_Pos ajustarFase(FT_Pos x) {
  return ((x + NV_FASE_GLIFO / 2) / NV_FASE_GLIFO) * NV_FASE_GLIFO;
}

static int desenharPie(hb_buffer_t *buffer, FT_Pos x, int linhaBase, int raio, int passe, int estilo,
                       unsigned char *rgba, int w, int h, int pitch) {
  unsigned int n;
  const hb_glyph_info_t *glifos = hb_buffer_get_glyph_infos(buffer, &n);
  const hb_glyph_position_t *posicoes = hb_buffer_get_glyph_positions(buffer, NULL);
  NvPieGlyph *pos = SDL_malloc(sizeof(*pos) * n);
  if (!pos) return 0;
  FT_Pos y = 0;
  for (unsigned int i = 0; i < n; i++) {
    pos[i].id = (uint16_t)glifos[i].codepoint;
    pos[i].x = ajustarFase(x + posicoes[i].x_offset) / (float)NV_UNIDADES_PX;
    pos[i].y = linhaBase - (y + posicoes[i].y_offset) / (float)NV_UNIDADES_PX;
    x += posicoes[i].x_advance;
    y += posicoes[i].y_advance;
  }
  int ok = nv_pie_rasterize(nuvio.dados, nuvio.tam, nuvio.corpo, pos, n, raio, passe, estilo,
                            rgba, w, h, pitch);
  SDL_free(pos);
  return ok;
}

int legnuvio_pie_compor(const unsigned char *dados, size_t tam, int corpo, const char *texto,
                       int asc, int raio, unsigned char *rgba, int w, int h, int pitch) {
  FT_Pos avanco;
  int largura;
  hb_buffer_t *buffer = moldar(dados, tam, corpo, texto, 0, &avanco, &largura);
  if (!buffer) return 0;
  int margem = raio + 1;
  FT_Pos x = (margem + (largura - avanco / NV_UNIDADES_PX) / 2) * NV_UNIDADES_PX;
  int ok = w == largura + 2 * margem &&
           desenharPie(buffer, x, asc + margem, raio, NV_PIE_BOTH, 0, rgba, w, h, pitch);
  hb_buffer_destroy(buffer);
  return ok;
}
SDL_Surface *legnuvio_subpixel_render(const unsigned char *dados, size_t tam, int corpo,
                                     const char *texto, SDL_Color cor, int altura, int asc, int raio, int estilo) {
  FT_Pos avanco;
  int largura;
  hb_buffer_t *buffer = moldar(dados, tam, corpo, texto, estilo, &avanco, &largura);
  if (!buffer) return NULL;
  if (altura == 0) {
    const FT_Size_Metrics *medidas = &nuvio.face->size->metrics;
    asc = (int)(medidas->ascender / NV_UNIDADES_PX);
    altura = asc - (int)(medidas->descender / NV_UNIDADES_PX) + 1;
  }
  int margem = raio ? raio + 1 : 0;
  SDL_Surface *out = nv_superficie(0, largura + 2 * margem,
                                  altura + 2 * margem, 32, SDL_PIXELFORMAT_ABGR8888);
  if (!out) {
    hb_buffer_destroy(buffer);
    return NULL;
  }
  SDL_FillRect(out, NULL, 0);
  FT_Pos x = (margem + (largura - avanco / NV_UNIDADES_PX) / 2) * NV_UNIDADES_PX;
  int ok = desenharPie(buffer, x, asc + margem, raio, raio ? NV_PIE_STROKE : NV_PIE_FILL, estilo,
                       out->pixels, out->w, out->h, out->pitch);
  hb_buffer_destroy(buffer);
  if (!ok) {
    SDL_FreeSurface(out);
    return NULL;
  }
  Uint32 rgb = SDL_MapRGBA(out->format, cor.r, cor.g, cor.b, 0);
  for (int j = 0; j < out->h; j++) {
    Uint32 *p = (Uint32 *)((Uint8 *)out->pixels + j * out->pitch);
    for (int i = 0; i < out->w; i++) {
      Uint32 a = ((p[i] >> 24) * cor.a + 127) / 255;
      p[i] = rgb | a << 24;
    }
  }
  return out;
}
