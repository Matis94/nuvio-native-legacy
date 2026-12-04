// O recuo por tecla cancela Next e espera progresso no destino.
// A memoria do unico pulo automatico continua pertencendo a intro.c.
// Seek presses go through seekgesto on every platform (no per-frame ramp).
#include "../src/player.c"
#include <assert.h>

int main(void) {
  assert(SDL_Init(SDL_INIT_TIMER) == 0);
  Uint32 agora = SDL_GetTicks() + 3000;
  aberto = 1; entrada = 1; comVideo = tocando = 0;
  duracaoSeg = 1500; posSeg = 1450;
  creditosauto_zerar(&creditosAuto);
  intro_auto_marcar(INTRO_CREDITOS, 1460);
  saltar(-1, 0, agora);                 // one press back
  assert(scrubbing && posSeg < 1450);
  assert(creditosAuto.buscaPendente && creditosAuto.buscaRecuo);
  assert(creditosAuto.inicioBusca == 1450 && creditosAuto.fimBusca == posSeg);
  assert(intro_auto_ja(INTRO_CREDITOS, 1460));
  // Continuar avancando nao altera o destino do recuo.
  double ate = creditosAuto.fimBusca;
  saltar(1, 0, agora + 300);
  player_atualizar(.05f, agora + 316);
  assert(creditosAuto.fimBusca == ate);
  SDL_Quit();
  puts("player_recuo: recuo por tecla confirmado; memoria unica de intro_auto preservada");
  return 0;
}
