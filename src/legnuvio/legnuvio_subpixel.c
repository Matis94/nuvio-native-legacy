#include "legnuvio_subpixel.h"
#include "sdlcompat.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb.h>
#include <hb-ft.h>
#include <hb-ot.h>
#include <limits.h>
#include <math.h>
#include <string.h>

#include "pie-raster.h"

#define NV_UNIDADES_PX 64
#define NV_ANDROID_UNIDADES_PX 256
#define NV_FASE_GLIFO 16
#define NV_FOLGA_GLIFO 2

// Font state private to the Outline (Nuvio) renderer.
static struct {
  FT_Library ft;
  FT_Face face;
  hb_font_t *hb;
  hb_font_t *hbAndroid;
  NvAndroid15Font *fonteAndroid;
  const unsigned char *dados;
  size_t tam;
  int corpo;
} nuvio;

// Identify the caller-owned primary font and retain its space advance.
static const unsigned char *fontePrincipal;
static unsigned int espacoPrincipalUnidades;
static unsigned int espacoPrincipalEm;

void legnuvio_subpixel_fonte_principal(const unsigned char *dados, size_t tam) {
  fontePrincipal = dados;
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

static void fecharFonteAndroid(void) {
  if (nuvio.hbAndroid) hb_font_destroy(nuvio.hbAndroid);
  nv_android15_font_destroy(nuvio.fonteAndroid);
  nuvio.hbAndroid = NULL;
  nuvio.fonteAndroid = NULL;
}

void legnuvio_subpixel_fechar(void) {
  fecharFonteAndroid();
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
  fecharFonteAndroid();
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

static hb_position_t avancoAndroid(hb_font_t *fonte, void *estado, hb_codepoint_t glifo,
                                   void *usuario) {
  (void)fonte;
  (void)usuario;
  return nv_android15_glyph_advance(estado, (uint16_t)glifo);
}

static int abrirFonteAndroid(void) {
  if (nuvio.hbAndroid) return 1;
  if (nuvio.tam > UINT_MAX) return 0;
  nuvio.fonteAndroid = nv_android15_font_create(nuvio.dados, nuvio.tam, nuvio.corpo);
  if (!nuvio.fonteAndroid) return 0;

  // HarfBuzz uses the OpenType tables for shaping and Skia for nominal advances.
  hb_blob_t *blob = hb_blob_create((const char *)nuvio.dados, (unsigned int)nuvio.tam,
                                  HB_MEMORY_MODE_READONLY, NULL, NULL);
  hb_face_t *face = hb_face_create(blob, 0);
  hb_font_t *base = hb_font_create(face);
  hb_ot_font_set_funcs(base);
  int escala = nuvio.corpo * NV_ANDROID_UNIDADES_PX;
  hb_font_set_scale(base, escala, escala);
  hb_font_set_ppem(base, nuvio.corpo, nuvio.corpo);
  nuvio.hbAndroid = hb_font_create_sub_font(base);
  hb_font_funcs_t *funcoes = hb_font_funcs_create();
  hb_font_funcs_set_glyph_h_advance_func(funcoes, avancoAndroid, NULL, NULL);
  hb_font_set_funcs(nuvio.hbAndroid, funcoes, nuvio.fonteAndroid, NULL);
  hb_font_funcs_destroy(funcoes);
  hb_font_destroy(base);
  hb_face_destroy(face);
  hb_blob_destroy(blob);
  return 1;
}

static int escritaRoboto(hb_script_t escrita) {
  return escrita == HB_SCRIPT_LATIN || escrita == HB_SCRIPT_GREEK ||
         escrita == HB_SCRIPT_CYRILLIC || escrita == HB_SCRIPT_COMMON;
}

static int espacoAndroid(const unsigned char *p) {
  if (*p == ' ') return 1;
  if (p[0] == 0xC2 && p[1] == 0xA0) return 2;
  if (p[0] == 0xE2 && p[1] == 0x80 && p[2] == 0xAF) return 3;
  return 0;
}

static int moldarRobotoAndroid(hb_buffer_t *linha, const char *texto) {
  hb_buffer_guess_segment_properties(linha);
  if (hb_buffer_get_direction(linha) != HB_DIRECTION_LTR ||
      !escritaRoboto(hb_buffer_get_script(linha))) return 0;
  if (!abrirFonteAndroid()) return 0;

  // Match Android's word boundaries before applying kerning and mark positions.
  hb_buffer_clear_contents(linha);
  hb_buffer_set_content_type(linha, HB_BUFFER_CONTENT_TYPE_GLYPHS);
  hb_buffer_t *palavra = hb_buffer_create();
  for (const char *inicio = texto; *inicio;) {
    int espaco = espacoAndroid((const unsigned char *)inicio);
    const char *fim = inicio + (espaco ? espaco : 1);
    if (!espaco) while (*fim && !espacoAndroid((const unsigned char *)fim)) ++fim;
    hb_buffer_clear_contents(palavra);
    hb_buffer_add_utf8(palavra, texto, -1, (unsigned int)(inicio - texto), (int)(fim - inicio));
    hb_buffer_guess_segment_properties(palavra);
    hb_shape(nuvio.hbAndroid, palavra, NULL, 0);
    hb_buffer_append(linha, palavra, 0, (unsigned int)-1);
    inicio = fim;
  }
  int ok = hb_buffer_allocation_successful(palavra) && hb_buffer_allocation_successful(linha);
  hb_buffer_destroy(palavra);
  return ok;
}

static hb_buffer_t *moldar(const unsigned char *dados, size_t tam, int corpo,
                            const char *texto, int estilo, FT_Pos *avanco, int *largura, int *unidades) {
  if (!texto || !*texto || !abrirFace(dados, tam, corpo)) return NULL;
  hb_buffer_t *buffer = hb_buffer_create();
  hb_buffer_add_utf8(buffer, texto, -1, 0, -1);
  hb_script_t suplementar = escritaSuplementar(buffer);
  int android = dados == fontePrincipal && corpo <= INT_MAX / NV_ANDROID_UNIDADES_PX && !estilo &&
                suplementar == HB_SCRIPT_INVALID;
  *unidades = android ? NV_ANDROID_UNIDADES_PX : NV_UNIDADES_PX;
  if (android) {
    if (!moldarRobotoAndroid(buffer, texto)) {
      hb_buffer_destroy(buffer);
      return NULL;
    }
  } else {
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
  }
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
    if (!android) posicoes[i].x_advance = arredondarAvanco(posicoes[i].x_advance);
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
  *largura = (int)((*avanco + 2 * *unidades - 1) / (2 * *unidades)) * 2 + 2 * folga;
  return buffer;
}

int legnuvio_subpixel_largura(const unsigned char *dados, size_t tam, int corpo, const char *texto, int estilo) {
  FT_Pos avanco;
  int largura, unidades;
  hb_buffer_t *buffer = moldar(dados, tam, corpo, texto, estilo, &avanco, &largura, &unidades);
  if (!buffer) return 0;
  hb_buffer_destroy(buffer);
  return largura;
}

static FT_Pos ajustarFase(FT_Pos x) {
  return ((x + NV_FASE_GLIFO / 2) / NV_FASE_GLIFO) * NV_FASE_GLIFO;
}

static int desenharPie(hb_buffer_t *buffer, FT_Pos x, int unidades, int linhaBase,
                       float raio, int passe, int estilo, Uint32 frente, Uint32 borda,
                       unsigned char *rgba, int w, int h, int pitch) {
  unsigned int n;
  const hb_glyph_info_t *glifos = hb_buffer_get_glyph_infos(buffer, &n);
  const hb_glyph_position_t *posicoes = hb_buffer_get_glyph_positions(buffer, NULL);
  NvPieGlyph *pos = SDL_malloc(sizeof(*pos) * n);
  if (!pos) return 0;
  FT_Pos y = 0;
  int android = unidades == NV_ANDROID_UNIDADES_PX;
  for (unsigned int i = 0; i < n; i++) {
    pos[i].id = (uint16_t)glifos[i].codepoint;
    FT_Pos glifoX = x + posicoes[i].x_offset;
    if (!android) glifoX = ajustarFase(glifoX);
    pos[i].x = glifoX / (float)unidades;
    pos[i].y = linhaBase - (y + posicoes[i].y_offset) / (float)unidades;
    x += posicoes[i].x_advance;
    y += posicoes[i].y_advance;
  }
  int ok = android ? nv_android15_rasterize(nuvio.fonteAndroid, pos, n, raio, passe,
                                           frente, borda, rgba, w, h, pitch)
                   : nv_pie_rasterize(nuvio.dados, nuvio.tam, nuvio.corpo, pos, n,
                                      raio, passe, estilo, rgba, w, h, pitch);
  SDL_free(pos);
  return ok;
}

static void alturaAutomatica(hb_buffer_t *buffer, int unidades, int *altura, int *asc) {
  const FT_Size_Metrics *medidas = &nuvio.face->size->metrics;
  int topo = -(int)(medidas->ascender / NV_UNIDADES_PX);
  int fundo = 1 - (int)(medidas->descender / NV_UNIDADES_PX);
  if (unidades == NV_ANDROID_UNIDADES_PX) {
    // Some marks extend beyond the font's nominal descent at certain sizes.
    unsigned int n;
    const hb_glyph_info_t *glifos = hb_buffer_get_glyph_infos(buffer, &n);
    const hb_glyph_position_t *posicoes = hb_buffer_get_glyph_positions(buffer, NULL);
    FT_Pos y = 0;
    for (unsigned int i = 0; i < n; ++i) {
      float superior, inferior;
      nv_android15_glyph_vertical_bounds(nuvio.fonteAndroid, (uint16_t)glifos[i].codepoint,
                                         &superior, &inferior);
      float deslocamento = -(y + posicoes[i].y_offset) / (float)unidades;
      topo = SDL_min(topo, (int)floorf(superior + deslocamento));
      fundo = SDL_max(fundo, (int)ceilf(inferior + deslocamento));
      y += posicoes[i].y_advance;
    }
  }
  *asc = -topo;
  *altura = fundo - topo;
}

int legnuvio_pie_compor(const unsigned char *dados, size_t tam, int corpo, const char *texto,
                       int asc, float raio, unsigned char *rgba, int w, int h, int pitch) {
  FT_Pos avanco;
  int largura, unidades;
  hb_buffer_t *buffer = moldar(dados, tam, corpo, texto, 0, &avanco, &largura, &unidades);
  if (!buffer) return 0;
  if (!asc) {
    int altura;
    alturaAutomatica(buffer, unidades, &altura, &asc);
  }
  int margem = (int)ceilf(raio) + 1;
  FT_Pos x = (margem + (largura - avanco / unidades) / 2) * unidades;
  int ok = w == largura + 2 * margem &&
           desenharPie(buffer, x, unidades, asc + margem, raio, NV_PIE_BOTH, 0, 0xffffffffu, 0xff000000u, rgba, w, h, pitch);
  hb_buffer_destroy(buffer);
  return ok;
}
SDL_Surface *legnuvio_subpixel_compor(const unsigned char *dados, size_t tam, int corpo,
                                     const char *texto, float raio, Uint32 frente, Uint32 borda,
                                     int *base, int *passo) {
  FT_Pos avanco;
  int largura, unidades, altura, asc;
  hb_buffer_t *buffer = moldar(dados, tam, corpo, texto, 0, &avanco, &largura, &unidades);
  if (!buffer) return NULL;
  SDL_Surface *out = NULL;
  if (unidades == NV_ANDROID_UNIDADES_PX) {
    alturaAutomatica(buffer, unidades, &altura, &asc);
    // At 1080p the antialiased 1.5 px stroke still fits in the original 2 px margin.
    int margem = (int)floorf(raio) + 1;
    out = nv_superficie(0, largura + 2 * margem, altura + 2 * margem, 32, SDL_PIXELFORMAT_ABGR8888);
    if (out) {
      SDL_FillRect(out, NULL, 0);
      // StaticLayout clears the low bit of each line's integer advance before centering.
      FT_Pos x = (margem + largura / 2 - (avanco / unidades) / 2) * unidades;
      if (!desenharPie(buffer, x, unidades, asc + margem, raio, NV_PIE_BOTH, 0,
                       frente, borda, out->pixels, out->w, out->h, out->pitch)) {
        SDL_FreeSurface(out);
        out = NULL;
      } else {
        // StaticLayout rounds the font ascent and descent separately.
        float escala = (float)corpo / nuvio.face->units_per_EM;
        *base = asc + margem;
        *passo = (int)lroundf(nuvio.face->ascender * escala) -
                 (int)lroundf(nuvio.face->descender * escala);
      }
    }
  }
  hb_buffer_destroy(buffer);
  return out;
}

SDL_Surface *legnuvio_subpixel_render(const unsigned char *dados, size_t tam, int corpo,
                                     const char *texto, SDL_Color cor, int altura, int asc, float raio, int estilo) {
  FT_Pos avanco;
  int largura, unidades;
  hb_buffer_t *buffer = moldar(dados, tam, corpo, texto, estilo, &avanco, &largura, &unidades);
  if (!buffer) return NULL;
  if (!altura) alturaAutomatica(buffer, unidades, &altura, &asc);
  int margem = raio ? (int)ceilf(raio) + 1 : 0;
  SDL_Surface *out = nv_superficie(0, largura + 2 * margem,
                                  altura + 2 * margem, 32, SDL_PIXELFORMAT_ABGR8888);
  if (!out) {
    hb_buffer_destroy(buffer);
    return NULL;
  }
  SDL_FillRect(out, NULL, 0);
  FT_Pos x = (margem + (largura - avanco / unidades) / 2) * unidades;
  int ok = desenharPie(buffer, x, unidades, asc + margem, raio, raio ? NV_PIE_STROKE : NV_PIE_FILL, estilo,
                       0xffffffffu, 0xff000000u, out->pixels, out->w, out->h, out->pitch);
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
