// Farscape "1 min restante" com o Simkl (05/12): o remoto so sabe a
// porcentagem; os minutos vem da duracao real gravada nesta TV, e a duracao
// de texto do Cinemeta nao vira "1 min".
#define main cwordem_regression_main
#include "../src/catalogo.h"
#include "cwordem_desc.c"
#include "jellyfin_stub.inc"
#undef main

static int nuncaASeguir(const char *id) { (void)id; return 0; }

static CatItem remoto(const char *id, int t, int e, int pct, int restante, long long ms) {
  CatItem c;
  memset(&c, 0, sizeof c);
  snprintf(c.imdb, sizeof c.imdb, "%s", id);
  snprintf(c.tipo, sizeof c.tipo, "series");
  c.temporada = t; c.episodio = e; c.progresso = pct;
  c.restanteMin = restante; c.retomadoMs = ms;
  return c;
}

int main(void) {
  CatItem v[3];
  int fora = 0, n;
  // Duracao de texto: "1h" era 1 minuto pelo atoi.
  assert(metaprov_minutos("45 min") == 45);
  assert(metaprov_minutos("45min") == 45);
  assert(metaprov_minutos("1h") == 60);
  assert(metaprov_minutos("1h 30min") == 90);
  assert(metaprov_minutos("2h58m") == 178);
  assert(metaprov_minutos("1:30") == 90);
  assert(metaprov_minutos("2 min") == 0);
  assert(metaprov_minutos("1") == 0);
  assert(metaprov_minutos("") == 0 && metaprov_minutos("N/A") == 0 && metaprov_minutos(NULL) == 0);

  prog_definir_relogio(relogioProg); prog_esquecer_tudo();
  // S2E9 tocado aqui: 2700 s, parado em 1404 s (52%), em 1000000 ms.
  assert(prog_gravar_local("tt0187636", 2, 9, 1404, 2700, -1));
  // Episodio que esta TV nunca tocou: fica o que o remoto trouxe.
  // 1) Simkl: paused_at 28 ms MAIS NOVO (arredondado ao segundo), "1 min".
  v[0] = remoto("tt0187636:2:9", 2, 9, 52, 1, 1000028);
  // 2) Trakt: paused_at mais velho; a posicao local vence, 2700-1404 s.
  v[1] = remoto("tt0187636:2:9", 2, 9, 52, 29, 999000);
  v[2] = remoto("tt0999999:1:2", 1, 2, 40, 33, 1000028);
  n = filtrarRemoto(v, 3, nuncaASeguir, &fora);
  assert(n == 3 && fora == 0);
  assert(v[0].progresso == 52 && v[0].restanteMin == 22);   // 2700 * 48% = 1296 s
  assert(v[1].progresso == 52 && v[1].restanteMin == 22);   // 1296 s
  assert(v[2].restanteMin == 33);
  // Duracao curta demais para ser de episodio nao manda nos minutos.
  prog_esquecer_tudo();
  assert(prog_gravar_local("tt0187636", 2, 9, 20, 40, -1));
  v[0] = remoto("tt0187636:2:9", 2, 9, 52, 7, 1000028);
  n = filtrarRemoto(v, 1, nuncaASeguir, &fora);
  assert(n == 1 && v[0].restanteMin == 7);
  puts("PASS: remote Continue watching minutes come from this TV's real duration; text runtimes parse hours");
  return 0;
}
