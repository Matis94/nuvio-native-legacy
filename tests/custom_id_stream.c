// Offline manifest + metadata + stream regression through the production worker.
#define main addonslista_legacy_main
#define rede_baixar legacy_baixar
#define rede_baixar_st legacy_baixar_st
#define stream_extrair fixture_stream_extrair
#define badges_detectar fixture_badges_detectar
#include "addonslista.c"
#undef main
#undef rede_baixar
#undef rede_baixar_st
#undef stream_extrair
#undef badges_detectar
char *rede_baixar(const char *, int);
char *rede_baixar_st(const char *, int, const char *const *, int *);
int stream_extrair(const char *, const char *, Stream **);
#include "../src/addons.c"
#include <assert.h>

static const char manifest[] = "{\"types\":[\"series\",\"movie\"],\"resources\":[\"meta\",{\"name\":\"stream\",\"idPrefixes\":[\"kart:\",\"moviebox:\"]}]}";
static const char meta[] = "{\"meta\":{\"id\":\"kart:dora\",\"videos\":[{\"id\":\"kart:é /pilot\",\"season\":1,\"episode\":1}]}}";
static const char streams[] = "{\"streams\":[{\"url\":\"https://fixture.invalid/video.mp4\"}]}";
#define STORE_ID "st:store:tb-webdl:12345678"
#define FILE_ID_1 STORE_ID ":stremthru:%2F%2Fstore%2Ftorbox%2FMTIzNDU2Nzg6MTIzNDU2Nw"
#define FILE_PATH_1 "/stream/other/" STORE_ID ":stremthru:%252F%252Fstore%252Ftorbox%252FMTIzNDU2Nzg6MTIzNDU2Nw.json"
#define FILE_ID_2 STORE_ID ":stremthru:%2F%2Fstore%2Ftorbox%2FMTIzNDU2Nzg6Mg"
#define FILE_PATH_2 "/stream/other/" STORE_ID ":stremthru:%252F%252Fstore%252Ftorbox%252FMTIzNDU2Nzg6Mg.json"
static int webdl, webdl_calls, webdl_cancel_after_meta, webdl_cancel;
static const char *webdl_base;
static const char *webdl_meta;
static const char *meta_path = "/meta/other/" STORE_ID ".json";

static char *webdlResponse(const char *url, int seconds) {
  assert(webdl_base && !strncmp(url, webdl_base, strlen(webdl_base)));
  const char *path = url + strlen(webdl_base);
  webdl_calls++;
  if (!strcmp(path, meta_path)) {
    assert(seconds == 10);
    if (webdl_cancel_after_meta) webdl_cancel = 1;
    return strdup(webdl_meta);
  }
  assert(seconds > 0 && seconds <= 8);
  if (!strcmp(path, FILE_PATH_1))
    return strdup("{\"streams\":[{\"url\":\"https://cdn.invalid/resolve/a\","
                  "\"behaviorHints\":{\"proxyHeaders\":{\"request\":{\"Referer\":\"https://fixture.invalid\","
                  "\"User-Agent\":\"StoreFixture\"}}}}]}");
  assert(!strcmp(path, FILE_PATH_2));
  return strdup("{\"streams\":[{\"url\":\"https://cdn.invalid/b.mkv\","
                "\"behaviorHints\":{\"filename\":\"sample B.mkv\"}}]}");
}

static int calls;
static char expected[512];
char *rede_baixar(const char *url, int seconds) {
  if (webdl) return webdlResponse(url, seconds);
  if (!strcmp(url, "https://arm.haglund.dev/api/v2/imdb?id=tt1375666")) {
    assert(seconds == 8);
    return strdup("{}");
  }
  if (strcmp(url, expected)) fprintf(stderr, "Unexpected fixture request: %s (%d s)\n", url, seconds);
  assert(seconds == (strstr(expected, "/stream/tv/") ? 12 : 30));
  assert(!strcmp(url, expected));
  calls++;
  return strdup(streams);
}
char *rede_baixar_st(const char *url, int seconds, const char *const *headers, int *status) {
  (void)headers; *status = 200; return rede_baixar(url, seconds);
}
static int cancelWebdl(void *ignored) {
  (void)ignored;
  return webdl_cancel;
}

static void checkWebdl(void) {
  const char *manifest = "{\"id\":\"fixture.shared\",\"resources\":[\"meta\","
      "{\"name\":\"stream\",\"types\":[\"other\"],\"idPrefixes\":[\"st:store:tb-webdl:\"]}]}";
  const char *aio = "{\"id\":\"fixture.aio\",\"resources\":[\"meta\","
      "{\"name\":\"stream\",\"types\":[\"movie\",\"series\"],\"idPrefixes\":[\"tt\"]}]}";
  nAddon = 2;
  for (int i = 0; i < nAddon; i++) {
    snprintf(addon[i].base, sizeof addon[i].base, "https://fixture.invalid/config-%d", i);
    snprintf(addon[i].nome, sizeof addon[i].nome, "Store %d", i);
    addon[i].ativo = 1;
    capacidadesDoManifesto(i, manifest);
  }
  char origem[16], base[NV_ADDON_URL_MAX];
  const uint64_t sessao = perfis_sessao_geracao();
  snprintf(origem, sizeof origem, "#%08x", nv_addon_base_hash(addon[1].base));
  assert(addons_base_por_origem_copiar(origem, base, sizeof base));
  assert(!strcmp(base, addon[1].base));
  webdl = 1;
  webdl_base = base;
  webdl_meta = "{\"meta\":{\"id\":\"" STORE_ID "\",\"type\":\"other\",\"videos\":["
               "{\"id\":\"" STORE_ID "\",\"title\":\"Parent ID\"},"
               "{\"id\":\"st:store:tb-webdl:999:foreign\",\"title\":\"Wrong item\"},"
               "{\"id\":\"" FILE_ID_1 "\",\"title\":\"FEL sample A.mp4\"},"
               "{\"id\":\"" FILE_ID_2 "\",\"title\":\"Another file.mkv\"}]}}";
  assert(strlen(FILE_ID_1) > 63);
  addons_definir_origem(base);
  addons_buscar(STORE_ID, "other");
  assert(fioVivo);
  pthread_join(fio, NULL);
  fioVivo = 0;
  assert(webdl_calls == 3 && nResultado == 2);
  assert(!strcmp(alvoId, STORE_ID) && !strcmp(alvoTipo, "other"));
  assert(!strcmp(resultado[0].url, "https://cdn.invalid/resolve/a"));
  assert(!strcmp(resultado[0].arquivo, "FEL sample A.mp4") && resultado[0].mp4 && resultado[0].arquivoReal);
  assert(strstr(resultado[0].cabecalhos, "Referer: https://fixture.invalid"));
  assert(strstr(resultado[0].cabecalhos, "User-Agent: StoreFixture"));
  assert(!strcmp(resultado[1].url, "https://cdn.invalid/b.mkv"));
  assert(!strcmp(resultado[1].arquivo, "sample B.mkv"));
  assert(!strcmp(resultado[0].provedor, "Store 1") && !strcmp(resultado[1].provedor, "Store 1"));
  free(resultado); resultado = NULL; nResultado = 0;

  // A second instance can publish the same item. Give it its own lookup.
  webdl_base = addon[0].base;
  // An aggregate catalog may publish files even if its generic stream
  // declaration doesn't cover the parent ID.
  capacidadesDoManifesto(0, aio);
  webdl_meta = "{\"meta\":{\"id\":\"" STORE_ID "\",\"type\":\"other\","
               "\"videos\":[{\"id\":\"" FILE_ID_2 "\",\"title\":\"B.mkv\"}]}}";
  Stream *l = NULL;
  assert(consultar(STORE_ID, "other", webdl_base, 1, NULL, NULL, &l, NULL, 0, sessao) == 1);
  assert(l && !strcmp(l[0].provedor, "Store 0") && webdl_calls == 5);
  free(l);

  // The download ID must never fall back to another add-on or to a movie ID.
  assert(consultar(STORE_ID, "other", NULL, 1, NULL, NULL, &l, NULL, 0, sessao) == 0);
  assert(!l && webdl_calls == 5);
  webdl_cancel_after_meta = 1;
  assert(consultar(STORE_ID, "other", webdl_base, 1, cancelWebdl, NULL, &l, NULL, 0, sessao) == -1);
  assert(!l && webdl_calls == 6);
  webdl = 0;
}

static void checkTorrentioAndStore(void) {
  const char *torrentio = "{\"id\":\"com.stremio.torrentio.addon\",\"resources\":["
      "{\"name\":\"stream\",\"types\":[\"movie\",\"series\",\"anime\"],\"idPrefixes\":[\"tt\",\"kitsu\"]},"
      "{\"name\":\"meta\",\"types\":[\"other\"],\"idPrefixes\":[\"torbox\"]}]}";
  static const char *const ids[] = {
    "torbox:torrents-123", "torbox:usenet-124", "torbox:webdl-125",
    "st:store:tb:126", "st:store:st-tb:127"
  };
  nAddon = 1;
  capacidadesDoManifesto(0, torrentio);
  webdl = 1;
  webdl_base = addon[0].base;
  const uint64_t sessao = perfis_sessao_geracao();
  char nome[740], resposta[1900], caminho[160];
  memset(nome, 'a', 690);
  memcpy(nome + 690, ".mkv", sizeof ".mkv");
  const int anterior = webdl_calls;
  for (size_t i = 0; i < sizeof ids / sizeof ids[0]; i++) {
    const char *id = ids[i];
    snprintf(caminho, sizeof caminho, "/meta/other/%s.json", id);
    snprintf(resposta, sizeof resposta,
             "{\"meta\":{\"id\":\"%s\",\"type\":\"other\",\"videos\":["
             "{\"id\":\"%s:1\",\"title\":\"%s\","
             "\"streams\":[{\"url\":\"https://fixture.invalid/file\"}]}]}}", id, id, nome);
    meta_path = caminho;
    webdl_meta = resposta;
    Stream *l = NULL;
    assert(consultar(id, "other", webdl_base, 1, NULL, NULL, &l, NULL, 0, sessao) == 1);
    assert(l && !strcmp(l[0].url, "https://fixture.invalid/file"));
    assert(!strcmp(l[0].arquivo, nome) && l[0].arquivoReal && strstr(l[0].descricao, nome));
    free(l);
  }
  assert(webdl_calls == anterior + (int)(sizeof ids / sizeof ids[0]));
  webdl = 0;
  meta_path = "/meta/other/" STORE_ID ".json";

  // This same provider still serves normal IMDb movie streams.
  strcpy(expected, "https://fixture.invalid/config-0/stream/movie/tt1375666.json");
  addons_buscar("tt1375666", "movie");
  assert(fioVivo);
  pthread_join(fio, NULL);
  fioVivo = 0;
  assert(nResultado == 1 && !strcmp(resultado[0].url, "https://fixture.invalid/video.mp4"));
  free(resultado); resultado = NULL; nResultado = 0;
}

int main(void) {
  nAddon = 2; memset(addon, 0, sizeof addon);
  strcpy(addon[0].base, "https://fixture.invalid");
  addon[0].ativo = addon[0].fonte = addon[0].sondado = 1;
  lerDeclaracao(manifest, chaveNaRaiz(manifest, NULL, "resources"), "stream",
                addon[0].streamTipos, addon[0].streamPref, &addon[0].nStreamPref);
  AddonPedido owner; copiarPedido(0, &owner);
  assert(aceitaStream(&owner, "series", "kart:dora"));
  assert(aceitaStream(&owner, "movie", "moviebox:film"));
  assert(!aceitaStream(&owner, "series", "tt123:1:1"));
  assert(!aceitaStream(&owner, "tv", "kart:dora"));
  strcpy(addon[1].base, "https://unrelated.invalid");
  addon[1].ativo = addon[1].fonte = addon[1].sondado = 1;
  strcpy(addon[1].streamPref[0], "tt"); addon[1].nStreamPref = 1;
  char video[64];
  const char *v = js_array(meta, NULL, "videos");
  assert(v && js_texto(v, js_fim(v), "id", video, sizeof video));
  for (int movie = 0; movie < 2; movie++) {
    const char *id = movie ? "moviebox:film /é" : video;
    const char *type = movie ? "movie" : "series";
    char encoded[256]; assert(nv_addon_id(encoded, sizeof encoded, id));
    assert(!strcmp(encoded, movie ? "moviebox:film%20%2F%C3%A9" : "kart:%C3%A9%20%2Fpilot"));
    snprintf(expected, sizeof expected, "https://fixture.invalid/stream/%s/%s.json", type, encoded);
    if (movie) {
      // String-form stream with no prefixes: the catalog owner is sufficient.
      addon[0].nStreamPref = addon[1].nStreamPref = 0;
      addons_definir_origem(addon[0].base);
    }
    addons_buscar(id, type);
    assert(fioVivo);
    pthread_join(fio, NULL); fioVivo = 0;
    assert(!strcmp(alvoId, id));
    assert(nResultado == 1);
    free(resultado); resultado = NULL; nResultado = 0;
  }
  char longId[160], alias[64];
  memset(longId, 'a', sizeof longId - 1); longId[sizeof longId - 1] = 0;
  memcpy(longId, "cnc:", 4);
  assert(idcanal_curto(longId, alias, sizeof alias));
  assert(!strncmp(alias, "~c:", 3));
  strcpy(addon[0].streamTipos, "|tv|");
  strcpy(addon[0].streamPref[0], "cnc:"); addon[0].nStreamPref = 1;
  strcpy(addon[1].streamPref[0], "tt"); addon[1].nStreamPref = 1;
  copiarPedido(0, &owner);
  assert(aceitaStream(&owner, "tv", alias));
  assert(!aceitaStream(&owner, "tv", "other:channel"));
  snprintf(expected, sizeof expected, "https://fixture.invalid/stream/tv/%s.json", longId);
  addons_definir_origem(addon[0].base);
  addons_buscar(alias, "tv");
  assert(fioVivo);
  pthread_join(fio, NULL); fioVivo = 0;
  assert(nResultado == 1);
  free(resultado); resultado = NULL; nResultado = 0;
  assert(calls == 3);
  checkWebdl();
  checkTorrentioAndStore();
  puts("PASS custom video IDs, long channel aliases, and TorBox WebDL file streams");
}
