#include "../src/streams.c"
#include <assert.h>

static void addon(const char *fields,const char *pref,int expected) {
  char json[12000];snprintf(json,sizeof json,"{\"streams\":[{\"url\":\"https://example.test/video\",%s}]}",fields);
  Stream *v=NULL;assert(stream_extrair(json,"Turkish provider name is not audio",&v)==1);
  ling_local_audio(pref);lista=v;n=1;soDub=1;
  int result=passaChips(0);
  if(result!=expected)fprintf(stderr,"Audio fallback mismatch: %s, language=%s, expected=%d, hints=%s, declared=%s\n",fields,pref,expected,v[0].audioRotulos,v[0].audioIdiomas);
  assert(result==expected);
  free(v);lista=NULL;n=0;
}
int main(void) {
  Stream s = {0};
  ling_local_audio("pl");
  snprintf(s.audioIdiomas, sizeof s.audioIdiomas, "Polish, eng");
  lista = &s; n = 1; soDub = 1;
  assert(passaChips(0) && "Polish preference must accept Polish audio");
  snprintf(s.audioIdiomas, sizeof s.audioIdiomas, "Portuguese");
  snprintf(s.legendaIdiomas, sizeof s.legendaIdiomas, "Polish");
  assert(!passaChips(0) && "Polish subtitles must not count as Polish audio");
  snprintf(s.audioIdiomas, sizeof s.audioIdiomas, "pol");
  assert(passaChips(0));
  snprintf(s.audioIdiomas, sizeof s.audioIdiomas, "pl-PL");
  assert(passaChips(0));
  ling_local_audio("en");
  assert(!passaChips(0));
  snprintf(s.audioIdiomas, sizeof s.audioIdiomas, "English");
  assert(passaChips(0));
  ling_local_audio("pt");
  assert(!passaChips(0));
  snprintf(s.audioIdiomas, sizeof s.audioIdiomas, "pt-BR");
  assert(passaChips(0));
  s.audioIdiomas[0] = s.legendaIdiomas[0] = 0;
  snprintf(s.rotulo, sizeof s.rotulo, "Dublado");
  assert(!passaChips(0) && "Unspecified dubbing is not declared audio");
  ling_local_audio("*");
  snprintf(s.audioIdiomas, sizeof s.audioIdiomas, "Polish");
  assert(passaChips(0) && "All audio languages leaves the filter open");
  ling_local_audio("~"); ling_definir_original("pl");
  snprintf(s.audioIdiomas, sizeof s.audioIdiomas, "Polish");
  assert(passaChips(0));
  const char *turkish[]={
    "\"title\":\"Movie.2026.1080p.TR.DUAL.mkv\"",
    "\"title\":\"Movie.1080p.TUR.mkv\"",
    "\"title\":\"Movie [Turkish] 1080p\"",
    "\"description\":\"Movie 1080p / Türkçe Dublaj\"",
    "\"title\":\"Movie Dublaj\"",
    "\"title\":\"🇹🇷 1080p\"",
    "\"title\":\"Movie🇹🇷\"",
    "\"title\":\"1080p🇹🇷🇬🇧\"",
    "\"title\":\"1080p\\ud83c\\uddf9\\ud83c\\uddf7\"",
    "\"name\":\"AIOStreams 🇹🇷\"",
    "\"filename\":\"Movie.turkce.1080p.mkv\"",
    "\"behaviorHints\":{\"filename\":\"Movie.1080p.tr.mkv\"}",
    "\"clientResolve\":{\"stream\":{\"raw\":{\"filename\":\"Movie.1080p.TUR.mkv\"}}}"
  };
  for(size_t i=0;i<sizeof turkish/sizeof *turkish;i++) {
    addon(turkish[i],"tr",1);addon(turkish[i],"pl",0);
  }
  const char *subtitles[]={
    "\"title\":\"Subtitles: Turkish\"",
    "\"title\":\"Turkish subtitles\"",
    "\"title\":\"TR SUB\"",
    "\"title\":\"Movie.1080p.TUR.ENG.SUBS.mkv\"",
    "\"title\":\"📝 🇹🇷\"",
    "\"title\":\"Multi Subs / 🇹🇷\"",
    "\"title\":\"Altyazı: TR\"",
    "\"title\":\"Subtitles: English | Turkish\"",
    "\"title\":\"Subtitles: English; Turkish\"",
    "\"title\":\"Subtitles:\\nTR\"",
    "\"title\":\"📝 TR | Turkish\"",
    "\"title\":\"📝 English 💾 1 GB | Turkish\"",
    "\"subtitleLanguages\":[\"tr\"]",
    "\"subtitles\":[{\"lang\":\"tr\",\"url\":\"https://example.test/tr.srt\"}]"
  };
  for(size_t i=0;i<sizeof subtitles/sizeof *subtitles;i++)addon(subtitles[i],"tr",0);
  addon("\"title\":\"🇹🇷 / 🇬🇧 Subs / 🇫🇷\"","tr",1);
  addon("\"title\":\"🇹🇷 / 🇬🇧 Subs / 🇫🇷\"","en",1);
  addon("\"title\":\"🇹🇷 / 🇬🇧 Subs / 🇫🇷\"","fr",0);
  addon("\"title\":\"📝 Turkish\\nAudio: English\"","en",1);
  addon("\"title\":\"📝 English\\n🌐 🇹🇷\"","tr",1);
  // Structured metadata remains authoritative; hints never invent tracks.
  addon("\"audioLanguages\":[\"en\"],\"title\":\"🇹🇷 TUR Dublaj\"","tr",0);
  addon("\"audioLanguages\":[\"tr\"],\"title\":\"English\"","tr",1);
  addon("\"title\":\"English\",\"description\":\"Audio: Turkish\"","en",0);
  const char *languages[]={"PL","Polish","Polski","🇵🇱","German","Deutsch","🇩🇪","French","VFF","🇫🇷","Spanish","🇲🇽","English","🇺🇸","Japanese","🇯🇵","ESP","Latino","LATAM","💃🏻","CHS","CHT","JP"};
  const char *codes[]={"pl","pl","pl","pl","de","de","de","fr","fr","fr","es","es","en","en","ja","ja","es","es","es","es","zh","zh","ja"};
  for(size_t i=0;i<sizeof languages/sizeof *languages;i++) {
    char field[256];snprintf(field,sizeof field,"\"title\":\"Movie [ %s ] 1080p\"",languages[i]);addon(field,codes[i],1);
  }
  addon("\"title\":\"Dual Audio Multi Dubbed\"","tr",0);
  addon("\"title\":\"Dublado\"","pt",0);
  addon("\"title\":\"https://TR.example.test/Turkish/🇹🇷\"","tr",0);
  addon("\"title\":\"it was a good film\"","it",0);
  addon("\"title\":\"Movie no language information\"","tr",0);
  addon("\"title\":\"TRIGGER TURKEY ENTR TUR1080p Turkishly\"","tr",0);
  addon("\"title\":\"Unknown\"","*",1);
  // Rare ISO codes in a title are words, not audio: "SG-1" is not Sango,
  // "ST" is not Sesotho; a common tag in the same name still counts.
  { Stream *t=NULL;
    assert(stream_extrair("{\"streams\":[{\"url\":\"https://example.test/sg\",\"title\":\"Stargate.SG-1.S01E01.ST.1080p.BluRay.x264\"},"
                          "{\"url\":\"https://example.test/sgpl\",\"title\":\"Stargate.SG-1.S01E01.PL.1080p.BluRay\"}]}","fixture",&t)==2);
    assert(!t[0].audioRotulos[0]);
    assert(!strcasecmp(t[1].audioRotulos,"pl"));
    free(t); }
  // Inferring a chip match must not change the explicit audio display.
  Stream *parsed=NULL;assert(stream_extrair("{\"streams\":[{\"url\":\"https://example.test/1\",\"title\":\"🇹🇷\"},{\"url\":\"https://example.test/2\"}]}","fixture",&parsed)==2);
  assert(!parsed[0].audioIdiomas[0] && parsed[0].audioRotulos[0] && !parsed[1].audioRotulos[0]);free(parsed);
  // Diagnostics distinguish absent audio evidence, subtitle-only hits and
  // matching streams hidden by the other source-sheet chips or addon tab.
  Stream diagnostic[6]={{0}};lista=diagnostic;n=6;soDub=1;soMp4=1;soCache=1;filtro=0;
  ling_local_audio("tr");
  snprintf(diagnostic[0].audioIdiomas,sizeof diagnostic[0].audioIdiomas,"tr");
  diagnostic[0].mp4=1;diagnostic[0].emCache=1;
  snprintf(diagnostic[1].audioRotulos,sizeof diagnostic[1].audioRotulos,"Turkish");
  diagnostic[1].mp4=1;
  snprintf(diagnostic[2].audioIdiomas,sizeof diagnostic[2].audioIdiomas,"en");
  snprintf(diagnostic[2].legendaIdiomas,sizeof diagnostic[2].legendaIdiomas,"tr");
  snprintf(diagnostic[3].audioRotulos,sizeof diagnostic[3].audioRotulos,"tr");
  snprintf(diagnostic[4].legendaIdiomas,sizeof diagnostic[4].legendaIdiomas,"tr");
  AudioFiltroResumo d=resumoFiltroAudio();
  assert(d.declarados==2 && d.rotulos==2 && d.desconhecidos==2);
  assert(d.casaDeclarado==1 && d.casaRotulo==2 && d.soLegenda==2);
  assert(d.mp4==1 && d.cache==1 && d.visiveis==1);
  snprintf(provedores[1],sizeof provedores[1],"another fixture addon");filtro=1;
  d=resumoFiltroAudio();assert(d.addon==1 && !d.visiveis);
  // Current source tabs use stable addon keys even when display names differ.
  snprintf(diagnostic[0].addonChave,sizeof diagnostic[0].addonChave,"fixture-key");
  snprintf(provChaves[1],sizeof provChaves[1],"fixture-key");
  d=resumoFiltroAudio();assert(d.visiveis==1 && !d.addon);
  diagnostic[0].addonChave[0]=provChaves[1][0]=0;
  // Live sources bypass VOD chips; diagnostic visibility must agree.
  filtro=0;n=1;memset(&diagnostic[0],0,sizeof diagnostic[0]);
  diagnostic[0].filtro.naoVod=1;
  assert(passaChips(0));
  d=resumoFiltroAudio();assert(d.visiveis==1 && !d.mp4 && !d.cache);
  filtro=0;soMp4=soCache=0;lista=NULL;n=0;
  // Real list publication, append and teardown exercise the open-sheet cache.
  Stream cacheRows[2]={{0}};
  strcpy(cacheRows[0].url,"https://example.test/first");
  strcpy(cacheRows[1].url,"https://example.test/second");
  strcpy(cacheRows[0].audioIdiomas,"pl");strcpy(cacheRows[1].audioRotulos,"en");
  stream_definir_lista(cacheRows,1);aberta=1;ling_local_audio("pl");
  assert(temAudioPreferido(&lista[0]) && audioFiltroCache.match[0]==2);
  stream_lista_acrescentar(cacheRows+1,1,0);
  assert(temAudioPreferido(&lista[0]) && !temAudioPreferido(&lista[1]));
  ling_local_audio("en");assert(!temAudioPreferido(&lista[0]) && temAudioPreferido(&lista[1]));
  stream_definir_lista(cacheRows+1,1);assert(temAudioPreferido(&lista[0]));
  stream_definir_lista(NULL,0);assert(!audioFiltroCache.match && !audioFiltroCache.cap);aberta=0;
  // Audio from another source: Persian written out in a label counts as a
  // version language; a subtitle line and the add-on's own name do not.
  { static Stream p; AudioExtEntrada e;
    static const struct { const char *rotulo, *descricao, *provedor; int fa; } C[] = {
      { "CopyStream 1080p", "Movie.2024.1080p\nFarsi Dubbed", "CopyStream", 1 },
      { "\xd8\xaf\xd9\x88\xd8\xa8\xd9\x84\xd9\x87 \xd9\x81\xd8\xa7\xd8\xb1\xd8\xb3\xdb\x8c 720p", "", "X", 1 },
      { "Movie 1080p PERSIAN", "", "X", 1 },
      { "Movie 1080p", "Farsi Sub", "X", 0 },
      { "Persian Streams 1080p", "", "Persian Streams", 0 },
      { "Movie 1080p", "Persiana", "X", 0 },
    };
    for (size_t i = 0; i < sizeof C / sizeof *C; i++) {
      memset(&p, 0, sizeof p);
      snprintf(p.url, sizeof p.url, "https://example.test/v%zu.mkv", i);
      snprintf(p.rotulo, sizeof p.rotulo, "%s", C[i].rotulo);
      snprintf(p.descricao, sizeof p.descricao, "%s", C[i].descricao);
      snprintf(p.provedor, sizeof p.provedor, "%s", C[i].provedor);
      stream_audioext_entrada(&p, &e);
      int tem = 0;
      for (int j = 0; j < e.nIdiomas; j++) if (!strcmp(e.idiomas[j], "fa")) tem = 1;
      if (tem != C[i].fa) fprintf(stderr, "Persian label mismatch: %s / %s\n", C[i].rotulo, C[i].descricao);
      assert(tem == C[i].fa);
    } }
  puts("PASS: selected-language chip, add-on label fallback, declared precedence and subtitle/URL/provider isolation, Persian in version labels");
  return 0;
}
