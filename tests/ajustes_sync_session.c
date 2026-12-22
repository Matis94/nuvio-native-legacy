#include "../src/sessao.c"

// Seed the session in memory. All account requests in these tests use fake HTTP.
void ajustes_sync_login_fixture(void) {
  pthread_mutex_lock(&tokTrava);
  identidadePerfilTravar();
  invalidarPerfil();
  snprintf(acesso, sizeof acesso, "%s", "settings-sync-fixture");
  snprintf(sub, sizeof sub, "%s", "settings-test");
  renovar[0] = 0;
  anonima = 0;
  expiraEm = 0;
  estado = SES_LOGADO;
  nv_perfil_sessao_destravar();
  pthread_mutex_unlock(&tokTrava);
}
