// Exercise the actual detail.c implementation (including the cached summary)
// without a GL context. The linker discards unrelated screen functions.
#include "../src/detail.c"
#include <assert.h>
static CatEp fixtureEps[CAT_EP_MAX];
static CatItem fixtureItem;
static int fixtureN, reads, knownReads, progressReads, animeCorrection, tvCorrection;
static unsigned fixtureRev=1, fixtureItems=1, fixtureWatch=1;
static int agendaSeason, agendaEpisode, watchedThrough;
const CatItem *cat_item(int i) { return i == 0 ? &fixtureItem : NULL; }
int cat_n_episodios(int i) { return i == 0 ? fixtureN : 0; }
const CatEp *cat_episodio(int i, int j) {
  reads++;
  return i == 0 && j >= 0 && j < fixtureN ? &fixtureEps[j] : NULL;
}
unsigned cat_versao_episodios(void) { return fixtureRev; }
unsigned cat_revisao_itens(void) { return fixtureItems; }
int ajustes_ep_correction(void) { return tvCorrection; }
int ajustes_ep_correction_anime(void) { return animeCorrection; }
unsigned vistoep_revisao(void) { return fixtureWatch; }
int vistoep_conhecido(const char *imdb) { knownReads++; return imdb && *imdb; }
int vistoep_estado(const char *imdb, int t, int e) {
  (void)imdb; progressReads++;
  return t==1 && e<=watchedThrough ? 1 : 0;
}
int extras_agenda_temporada(void) { return agendaSeason; }
int extras_agenda_episodio(void) { return agendaEpisode; }

int main(void) {
  idx=0; temporada=0; fixtureN=1421;
  fixtureItem.nTemporadas=1; fixtureItem.temporadas[0]=1;
  strcpy(fixtureItem.imdb,"tt9999999");
  for(int i=0;i<fixtureN;i++) {
    fixtureEps[i].temporada=1; fixtureEps[i].episodio=i+1;
    snprintf(fixtureEps[i].vid,sizeof fixtureEps[i].vid,"kitsu:1:%d",i+1);
  }
  assert(epVisiveis()==1421 && epAbsoluto(239)==239 && epAbsoluto(240)==240);
  assert(epAbsoluto(1420)==1420 && epAbsoluto(1421)==-1);
  reads=0;
  for(int i=0;i<1000;i++) { assert(epVisiveis()==1421); assert(epAbsoluto(1400)==1400); }
  assert(reads==0);
  int total, seen, future, knows;
  watchedThrough=12;
  contarTemporada(&total,&seen,&future,&knows);
  assert(total==1421 && seen==12 && future==0 && knows);
  reads=knownReads=progressReads=0;
  for(int i=0;i<1000;i++) contarTemporada(&total,&seen,&future,&knows);
  assert(reads==0 && knownReads==0 && progressReads==0);
  watchedThrough=13; fixtureWatch++;
  contarTemporada(&total,&seen,&future,&knows); assert(seen==13);
  agendaSeason=1; agendaEpisode=1420;
  contarTemporada(&total,&seen,&future,&knows); assert(future==2);

  // Simulate catalog synchronization: empty, then republished, then corrected
  // presentation on the same canonical data. Actual source IDs do not change.
  fixtureN=0; fixtureRev++;
  assert(epVisiveis()==0 && epAbsoluto(1400)==-1);
  fixtureN=1421; fixtureRev++;
  assert(epVisiveis()==1421 && epAbsoluto(1420)==1420);
  for(int i=0;i<fixtureN;i++) {
    fixtureEps[i].displayAnime=1; fixtureEps[i].displayT=i/62+1;
    fixtureEps[i].displayE=i%62+1;
  }
  fixtureRev++; animeCorrection=1; temporada=22;
  assert(epVisiveis()==57 && epAbsoluto(56)==1420);
  foco.fileira=SEC_EPISODIOS; foco.coluna=0; foco.nColunas[SEC_EPISODIOS]=57;
  assert(detail_ep_borda(-1) && temporada==21 && foco.coluna==61 &&
         epAbsoluto(foco.coluna)==1363);
  assert(detail_ep_borda(1) && temporada==22 && foco.coluna==0 &&
         epAbsoluto(0)==1364);
  animeCorrection=0; temporada=0;
  assert(epVisiveis()==1421 && epAbsoluto(1420)==1420);
  assert(!strcmp(cat_episodio(idx,epAbsoluto(1420))->vid,"kitsu:1:1421"));
  puts("PASS: production episode index, summary, real season-boundary navigation, sync, canonical IDs");
  return 0;
}
