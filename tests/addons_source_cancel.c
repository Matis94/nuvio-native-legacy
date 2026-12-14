// Foreground request replacement on webOS, with a transport that blocks until
// its real cancellation token is raised. No private or external URLs.
#define NV_WEBOS
#define rede_baixar_st fixture_download_st
#define rede_baixar fixture_download
#define stream_lista_acrescentar fixture_stream_add
#define fontecache_guardar_sessao fixture_cache_store
#define main addonslista_fixture_main
#include "addonslista.c"
#undef main
#undef rede_baixar
#undef rede_baixar_st
#undef stream_lista_acrescentar
#undef fontecache_guardar_sessao
void stream_lista_acrescentar(const Stream *,int,int);
void fontecache_guardar_sessao(const char *,const char *,const Stream *,int,uint64_t);
char *rede_baixar(const char *,int);
char *rede_baixar_st(const char *,int,const char *const *,int *);
#include "../src/addons.c"
#include <assert.h>
#include <stdatomic.h>
static _Thread_local const int *token;
static atomic_int started, aborted, second, obsolete, newest;
static atomic_int stalePublished, staleCached, published, cached;
void stream_lista_acrescentar(const Stream *v,int n,int order) {
  (void)order;
  for(int i=0;i<n;i++) {
    if(strstr(v[i].url,"obsolete")) atomic_fetch_add(&stalePublished,1);
    else atomic_fetch_add(&published,1);
  }
}
void fontecache_guardar_sessao(const char *id,const char *type,const Stream *v,int n,uint64_t sessao) {
  (void)id;(void)type;(void)sessao;
  for(int i=0;i<n;i++) {
    if(strstr(v[i].url,"obsolete")) atomic_fetch_add(&staleCached,1);
    else atomic_fetch_add(&cached,1);
  }
}

void rede_cancelamento_fio(const int *p) { token=p; }
char *rede_baixar(const char *url,int seconds) { return fixture_download(url,seconds); }
char *rede_baixar_st(const char *url,int seconds,const char *const *h,int *status) {
  (void)h; (void)seconds;
  *status=200;
  if(strstr(url,"/stream/") && strstr(url,"tt9000001")) {
    int x=atomic_fetch_add(&started,1);
    if(x==0) {
      assert(token);
      for(int i=0;i<3000 && !__atomic_load_n(token,__ATOMIC_ACQUIRE);i++) usleep(1000);
      assert(__atomic_load_n(token,__ATOMIC_ACQUIRE));
      atomic_fetch_add(&aborted,1);
      // A race can deliver the old HTTP response just as cancellation wins.
      return strdup("{\"streams\":[{\"url\":\"https://example.invalid/obsolete.mp4\"}]}");
    }
    atomic_fetch_add(&second,1);
    return strdup("{\"streams\":[{\"url\":\"https://example.invalid/reopened.mp4\"}]}");
  }
  if(strstr(url,"/stream/") && strstr(url,"tt9000002")) atomic_fetch_add(&obsolete,1);
  if(strstr(url,"/stream/") && strstr(url,"tt9000003")) atomic_fetch_add(&newest,1);
  return strdup("{\"streams\":[{\"url\":\"https://example.invalid/new.mp4\"}]}");
}
int main(void) {
  AddonRemoto a={.nome="Fixture",.url="https://test.invalid/manifest.json",.ativo=1};
  assert(addons_definir_lista(&a,1));
  addons_manifesto_lido(0,"{\"resources\":[{\"name\":\"stream\",\"types\":[\"movie\"],\"idPrefixes\":[\"tt\"]}]}");
  addons_buscar("tt9000001","movie");
  for(int i=0;i<1000 && !atomic_load(&started);i++) usleep(1000);
  assert(atomic_load(&started)==1);
  // Same target is kept; then B and C supersede the running request.
  addons_buscar("tt9000001","movie"); assert(!buscaRetirada());
  addons_buscar("tt9000002","movie"); assert(buscaRetirada());
  addons_buscar("tt9000003","movie");
  assert(!strcmp(pendId,"tt9000003"));
  for(int i=0;i<2000 && addons_estado()==ADD_BUSCANDO;i++) usleep(1000);
  assert(addons_estado()==ADD_PRONTO && !pendId[0]);
  assert(atomic_load(&aborted)==1 && atomic_load(&started)==1);
  assert(atomic_load(&obsolete)==0 && atomic_load(&newest)==1 && !buscaRetirada());
  assert(!atomic_load(&stalePublished) && !atomic_load(&staleCached) && atomic_load(&published)==1 && atomic_load(&cached)==1);
  // The same original target can be opened again with a new token.
  addons_buscar("tt9000001","movie");
  for(int i=0;i<2000 && addons_estado()==ADD_BUSCANDO;i++) usleep(1000);
  assert(addons_estado()==ADD_PRONTO && atomic_load(&second)==1);
  puts("PASS: obsolete transport cancelled, no retry or stale publish, latest target wins");
  return 0;
}
