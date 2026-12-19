// Outline (sharp) expands each glyph with a rounded stroke. It stays
// dark next to the stem and ends before the outer edge of the soft Outline.
//   bash tests/legenda_contorno_nitido_shot.sh <dir>
#include "gfx.h"
#include "text.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LW 1920
#define LH 1080
static GLuint fbo, fboTex;
static unsigned char quadro[LW * LH * 4];

static void ler(void) {
  glFinish(); glBindFramebuffer(GL_FRAMEBUFFER, fbo); glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, LW, LH, GL_RGBA, GL_UNSIGNED_BYTE, quadro);
}
static int px(int x, int y) { return quadro[((size_t)(LH - 1 - y) * LW + x) * 4]; }

static void salvar(const char *dir, const char *id, int x0, int y0, int w, int h) {
  SDL_Surface *s = SDL_CreateRGBSurface(0, w, h, 24, 0xff, 0xff00, 0xff0000, 0);
  char nome[700]; int x, y;
  for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
    unsigned char *d = (unsigned char *)s->pixels + y * s->pitch + x * 3;
    const unsigned char *o = quadro + ((size_t)(LH - 1 - (y0 + y)) * LW + x0 + x) * 4;
    d[0] = o[0]; d[1] = o[1]; d[2] = o[2];
  }
  snprintf(nome, sizeof nome, "%s/%s.bmp", dir, id);
  assert(SDL_SaveBMP(s, nome) == 0);
  SDL_FreeSurface(s);
  fprintf(stderr, "captura: %s\n", nome);
}

// One subtitle line on a bright frame with the given border (1 or 3).
static void linha(const char *dir, const char *id, const char *texto, int borda, unsigned rgb) {
  txt_novo_quadro();
  TxtEstilo est = TXT_LEG_120;
  TxtLinha cor = txt_linha_corta_enfase(est, texto, 255, 255, 255, 255, 1e9f, TXT_FAMILIA_JAKARTA, 0);
  TxtLinha bor = txt_linha_corta_enfase(est, texto, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 255, 1e9f,
                                        TXT_FAMILIA_JAKARTA, txt_borda_enfase(borda));
  float m = txt_borda_margem(est, borda), X = (LW - cor.w) / 2.0f, Y = 500;
  assert(cor.tex && bor.tex && m > 0.0f);
  glClearColor(.86f, .88f, .92f, 1); glClear(GL_COLOR_BUFFER_BIT);
  txt_desenhar_borda(bor, X, Y, borda, m, 1.0f);
  txt_desenhar_alpha(cor, X, Y, 1.0f);
  ler();
  salvar(dir, id, (int)X - 24, (int)Y - 16, cor.w + 48, cor.h + 32);
}

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : "/tmp";
  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO) == 0);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifdef __linux__
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  SDL_Window *w = SDL_CreateWindow("legenda contorno nitido", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN); assert(w);
  SDL_GLContext gl = SDL_GL_CreateContext(w); assert(gl);
  glGenTextures(1, &fboTex); glBindTexture(GL_TEXTURE_2D, fboTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, LW, LH, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);
  assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glViewport(0, 0, LW, LH); gfx_tamanho_alvo(LW, LH); assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app", 1));

  txt_novo_quadro();
  TxtEstilo est = TXT_LEG_120;
  TxtLinha cor = txt_linha_corta_enfase(est, "I", 255, 255, 255, 255, 1e9f, TXT_FAMILIA_JAKARTA, 0);
  TxtLinha suave = txt_linha_corta_enfase(est, "I", 0, 0, 0, 255, 1e9f, TXT_FAMILIA_JAKARTA, TXT_ENF_SUAVE);
  TxtLinha nitido = txt_linha_corta_enfase(est, "I", 0, 0, 0, 255, 1e9f, TXT_FAMILIA_JAKARTA, TXT_ENF_NITIDO);
  TxtLinha nuvio = txt_linha_corta_enfase(est, "I", 0, 0, 0, 255, 1e9f, TXT_FAMILIA_JAKARTA, TXT_ENF_NUVIO);
  TxtLinha grosso = txt_linha_corta_enfase(est, "I", 0, 0, 0, 255, 1e9f, TXT_FAMILIA_JAKARTA, TXT_ENF_GROSSO);
  float margens[] = { txt_borda_margem(est, LEG_BORDA_SUAVE), txt_borda_margem(est, LEG_BORDA_NITIDA),
                      txt_borda_margem(est, LEG_BORDA_NUVIO) };
  float X = 900, Y = 500;
  assert(cor.tex && suave.tex && nitido.tex && nuvio.tex && grosso.tex);
  assert(margens[0] > margens[1] && margens[1] > margens[2] && margens[2] > 0.0f);
  // Each outline has its own cached texture even when the text and color match.
  assert(suave.tex != nitido.tex && nitido.tex != nuvio.tex && grosso.tex != nuvio.tex);
  assert(nuvio.w < nitido.w && nitido.w < suave.w);
  assert(txt_borda_enfase(0) == 0 && txt_borda_enfase(2) == 0 && txt_borda_margem(est, 2) == 0.0f);

  // Stem bounding box: the white line alone on black (>= 128).
  int x, y, x0 = LW, x1 = -1, y0 = LH, y1 = -1;
  glBindFramebuffer(GL_FRAMEBUFFER, fbo); glViewport(0, 0, LW, LH);
  glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
  txt_desenhar_alpha(cor, X, Y, 1.0f);
  ler();
  for (y = (int)Y - 10; y < (int)Y + cor.h + 10; y++) for (x = (int)X - 10; x < (int)X + cor.w + 10; x++)
    if (px(x, y) >= 128) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
  assert(x1 > x0 && y1 > y0);
  int ym = (y0 + y1) / 2, fundo;

  TxtLinha bordas[] = { suave, nitido, nuvio };
  const int estilos[] = { LEG_BORDA_SUAVE, LEG_BORDA_NITIDA, LEG_BORDA_NUVIO };
  int fora1[3], fora2[3], fora4[3];
  for (int k = 0; k < 3; k++) {
    glClearColor(.82f, .82f, .82f, 1); glClear(GL_COLOR_BUFFER_BIT);
    txt_desenhar_borda(bordas[k], X, Y, estilos[k], margens[k], 1.0f);
    txt_desenhar_alpha(cor, X, Y, 1.0f);
    ler();
    fundo = px(x0 - 30, ym);
    fora1[k] = px(x0 - 1, ym);
    fora2[k] = px(x0 - 2, ym);
    fora4[k] = px(x0 - 4, ym);
    fprintf(stderr, "borda %d: fundo %d, 1px %d, 2px %d, 4px %d\n",
            estilos[k], fundo, fora1[k], fora2[k], fora4[k]);
  }
  assert(fora2[0] < 60 && fora2[1] < 40);
  assert(fora4[0] < fundo - 20 && abs(fora4[1] - fundo) <= 3);
  assert(fora1[2] < 60 && fora2[2] > fora2[1] + 80 && abs(fora4[2] - fundo) <= 3);

  linha(dir, "linha-contorno", "Gdzie byłeś całą noc? Szukałem cię wszędzie.", 1, 0x222222u);
  linha(dir, "linha-contorno-nitido", "Gdzie byłeś całą noc? Szukałem cię wszędzie.", 3, 0x000000u);
  linha(dir, "linha-contorno-nuvio", "Gdzie byłeś całą noc? Szukałem cię wszędzie.", LEG_BORDA_NUVIO, 0x000000u);
  printf("legenda_contorno_nitido_shot: ok\n");
  return 0;
}
