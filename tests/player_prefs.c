// PROVA DA ISSUE #42 ("Settings are not getting saved (in player caption
// settings mainly)"): o estilo de legenda (art/player.txt) era gravado na
// pasta de ARTE (SDL_GetBasePath()+"art"), nao na de DADOS — main.c so
// resolvia isso para ajustes.c (ajustes_dir). Numa TV real, sem saida limpa
// (o processo e MORTO, nao fechado), o que sobrevive e o que foi escrito no
// diretorio de dados de verdade; a pasta de arte e tratada como cache.
//
// Este teste roda em DOIS PROCESSOS separados de proposito — "mata o
// processo e reabre" so prova alguma coisa se for um processo NOVO, com os
// `static` de player.c todos voltando ao valor inicial. Ver tests/player_prefs.sh.
//
//   argv[1] == "escrever": abre uma sessao, muda leg_cor/leg_borda, fecha.
//   argv[1] == "ler":      abre uma sessao NOVA e confere que o ajuste veio
//                          do arquivo — e que o arquivo esta na pasta de
//                          DADOS (NUVIO_DADOS), nao na de arte.
#include "player.h"
#include "video.h"
#include "catalogo.h"
#include "dados.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
  const char *dados = getenv("NUVIO_DADOS");
  const char *arte  = getenv("NUVIO_ARTE_TESTE");
  char caminhoDados[600], caminhoArte[600];
  assert(dados && *dados && "defina NUVIO_DADOS (regra do repo: nunca ~/.nuvio)");
  assert(arte && *arte && "defina NUVIO_ARTE_TESTE");
  assert(argc >= 2);
  // The compact menu preserves every retained saved ID. Removed variants
  // migrate to the corresponding original colour instead of a random swatch.
  static const int ids[] = {0, 1, 2, 3, 4, 5, 6, 15, 16, 9, 11, 13};
  static const unsigned rgb[] = {0xffffff, 0xffde30, 0x40e070, 0x4e9cff, 0xff5050,
                                0x121212, 0xd9d9d9, 0xb3b3b3, 0x8c8c8c,
                                0x00ffff, 0xff00ff, 0xffa500};
  assert(VIDEO_LEG_NCORES == (int)(sizeof ids / sizeof *ids));
  for (int i = 0; i < VIDEO_LEG_NCORES; i++) {
    assert(video_legenda_cor_gravar(i) == ids[i]);
    assert(video_legenda_cor_ler(ids[i]) == i);
    assert(video_legenda_texto_rgb(i) == rgb[i]);
    assert(video_legenda_cor_sync_ler(video_legenda_cor_sync_gravar(i)) == i);
  }
  assert(video_legenda_cor_ler(7) == 6);
  assert(video_legenda_cor_ler(8) == 1);
  assert(video_legenda_cor_ler(10) == 2);
  assert(video_legenda_cor_ler(12) == 4);
  assert(video_legenda_cor_ler(14) == 2);
  assert(video_legenda_cor_ler(-1) == -1 && video_legenda_cor_ler(17) == -1);
  assert(video_legenda_cor_sync_ler(-1) == -1 && video_legenda_cor_sync_ler(16) == -1);
  assert(video_legenda_texto_rgb(video_legenda_cor_sync_ler(8)) == 0x00ffffu);
  assert(video_legenda_texto_rgb(video_legenda_cor_sync_ler(10)) == 0xff00ffu);
  assert(video_legenda_texto_rgb(video_legenda_cor_sync_ler(12)) == 0xffa500u);
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);

  // MESMA SEQUENCIA DE main.c: dados_iniciar resolve o diretorio real (honra
  // NUVIO_DADOS), player_dir recebe dados_dir() com dirArte de reserva —
  // exatamente as duas linhas acrescentadas em main.c por este conserto.
  dados_iniciar(arte);
  player_dir(dados_dir()[0] ? dados_dir() : arte);

  snprintf(caminhoDados, sizeof caminhoDados, "%s/player.txt", dados);
  snprintf(caminhoArte,  sizeof caminhoArte,  "%s/player.txt", arte);

  if (!strcmp(argv[1], "escrever")) {
    player_abrir(0, NULL);   // le o arquivo (ainda nao existe: fica no padrao)
    VideoLegendaEstilo *e = player_leg_estilo();
    e->cor = video_legenda_cor_ler(15);   // gray uses the new saved ID
    e->borda = 2;         // sombra
    e->tamanho = 150;
    e->opacidade = leg_opacidade_modo(65);
    player_leg_estilo_mudou();   // GRAVA — e o que estava indo para a pasta errada
    printf("[teste] gravado: cor=%d borda=%d tamanho=%d opacidade=%d%%\n", e->cor, e->borda, e->tamanho, leg_opacidade_pct(e->opacidade));
    return 0;
  }

  if (!strcmp(argv[1], "ler")) {
    // PROCESSO NOVO: legEstilo volta ao valor de fabrica (120,0,0,3,1,0,0,..)
    // ate prefsLer() rodar dentro de player_abrir.
    player_abrir(0, NULL);
    VideoLegendaEstilo *e = player_leg_estilo();
    FILE *fd;
    printf("[teste] lido: cor=%d borda=%d tamanho=%d opacidade=%d%%\n", e->cor, e->borda, e->tamanho, leg_opacidade_pct(e->opacidade));
    if (video_legenda_texto_rgb(e->cor) != 0xb3b3b3u || e->borda != 2 || e->tamanho != 150 || leg_opacidade_pct(e->opacidade) != 65) {
      fprintf(stderr, "FALHOU: ajuste nao sobreviveu ao processo novo "
                       "(cor=%d borda=%d tamanho=%d opacidade=%d%%, esperava Cinza/2/150/65%%)\n",
              e->cor, e->borda, e->tamanho, leg_opacidade_pct(e->opacidade));
      return 1;
    }
    fd = fopen(caminhoDados, "r");
    if (!fd) {
      fprintf(stderr, "FALHOU: player.txt nao esta na pasta de DADOS (%s)\n", caminhoDados);
      return 1;
    }
    fclose(fd);
    fd = fopen(caminhoArte, "r");
    if (fd) {
      fclose(fd);
      fprintf(stderr, "FALHOU: player.txt tambem foi escrito na pasta de ARTE (%s) — "
                       "a pasta errada continua recebendo o arquivo\n", caminhoArte);
      return 1;
    }
    printf("PASS: ajuste sobreviveu a um processo novo, gravado na pasta de dados.\n");
    return 0;
  }

  // Sign-fix migration: a leg_atraso saved before the fix (no
  // leg_atraso_sinal marker) is negated exactly once. "migrar" seeds the old
  // file and expects -1500; "migrado" (new process) expects it unchanged.
  if (!strcmp(argv[1], "migrar") || !strcmp(argv[1], "migrado")) {
    if (!strcmp(argv[1], "migrar")) {
      FILE *fw = fopen(caminhoDados, "w");
      assert(fw);
      fprintf(fw, "aspecto 0\nleg_atraso 1500\nleg_opacidade 1\nleg_cor 7\nleg_borda 0\nleg_sombra 1\n");
      fclose(fw);
    }
    player_abrir(0, NULL);
    VideoLegendaEstilo *e = player_leg_estilo();
    int a = e->atrasoMs;
    assert(video_legenda_texto_rgb(e->cor) == 0xd9d9d9u);
    assert(e->borda == 2);
    assert(video_legenda_cor_ler(6) == video_legenda_cor_ler(7));
    assert(leg_opacidade_pct(player_leg_estilo()->opacidade)==75);
    printf("[teste] %s: leg_atraso=%d\n", argv[1], a);
    if (a != -1500) { fprintf(stderr, "FALHOU: esperava -1500, veio %d\n", a); return 1; }
    return 0;
  }

  fprintf(stderr, "uso: %s escrever|ler|migrar|migrado\n", argv[0]);
  return 2;
}
