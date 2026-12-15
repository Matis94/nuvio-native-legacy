#ifndef NV_EPISODEVIEW_H
#define NV_EPISODEVIEW_H
#include "catalogo.h"
#include "vistoep.h"

// The view is intentionally read-only: all playback, progress, tracking,
// comments and rating APIs still receive the original CatEp.temporada/episodio.
// Standalone view fixtures need not link the complete settings screen.
extern int ajustes_ep_correction(void) __attribute__((weak));
extern int ajustes_ep_correction_anime(void) __attribute__((weak));
extern int cat_numeracao_exibicao(const char *,int *,int *) __attribute__((weak));
// The input pair is always a local copy for a label, never the playback key.
static inline int epview_label_pair(const char *id,int *t,int *e) {
  return cat_numeracao_exibicao ? cat_numeracao_exibicao(id,t,e) : 0;
}
static inline int epview_label_flags(void) {
  return (ajustes_ep_correction && ajustes_ep_correction() ? 1 : 0) |
         (ajustes_ep_correction_anime && ajustes_ep_correction_anime() ? 2 : 0);
}

static inline int epview_enabled(const CatEp *e) {
  if (e && e->displayAnime) return ajustes_ep_correction_anime && ajustes_ep_correction_anime();
  return !ajustes_ep_correction || ajustes_ep_correction();
}
static inline int epview_t(const CatEp *e) { return e->displayE>0 && epview_enabled(e) ? e->displayT : e->temporada; }
static inline int epview_e(const CatEp *e) { return e->displayE>0 && epview_enabled(e) ? e->displayE : e->episodio; }
static inline int epview_mapped(int idx) {
  const CatEp *e=cat_episodio(idx,0);
  return e && e->displayE>0 && epview_enabled(e);
}
static inline int epview_pair(int idx,int *t,int *e) {
  if (!epview_mapped(idx)) return 0;
  for(int i=0,n=cat_n_episodios(idx);i<n;i++) {
    const CatEp *p=cat_episodio(idx,i);
    if(p && p->temporada==*t && p->episodio==*e && p->displayE>0) {
      *t=p->displayT; *e=p->displayE; return 1;
    }
  }
  return 0;
}
// The common tab list stays canonical for whole-title operations and old
// callers. Derive presentation tabs only for the rare mapped title; cache
// by the same episode revision used by the other derived views.
static inline int epview_tabs(int idx,int *out) {
  const CatItem *ci=cat_item(idx);
  if (!ci) return 0;
  if (!epview_mapped(idx)) {
    for(int i=0;i<ci->nTemporadas;i++) out[i]=ci->temporadas[i];
    return ci->nTemporadas;
  }
  static int lastIdx=-1,nTabs,tabs[CAT_TEMP_MAX];
  static unsigned lastRev;
  unsigned rev=cat_versao_episodios();
  if(lastIdx!=idx || lastRev!=rev) {
    lastIdx=idx; lastRev=rev; nTabs=0;
    for(int i=0,n=cat_n_episodios(idx);i<n;i++) {
      const CatEp *e=cat_episodio(idx,i);
      if(!e) continue;
      int t=epview_t(e),j=0;
      for(;j<nTabs && tabs[j]>0 && (t==0 || tabs[j]<t);j++) {}
      if(j<nTabs && tabs[j]==t) continue;
      if(nTabs>=CAT_TEMP_MAX) continue;
      for(int k=nTabs;k>j;k--) tabs[k]=tabs[k-1];
      tabs[j]=t; nTabs++;
    }
  }
  for(int i=0;i<nTabs;i++) out[i]=tabs[i];
  return nTabs;
}
static inline int epview_nt(int idx) { int tabs[CAT_TEMP_MAX]; return epview_tabs(idx,tabs); }
static inline int epview_tab(int idx,int col,int fallback) {
  int tabs[CAT_TEMP_MAX],n=epview_tabs(idx,tabs);
  return n ? tabs[col>=0 && col<n ? col : 0] : fallback;
}
static inline int epview_col(int idx,int displayT) {
  int tabs[CAT_TEMP_MAX],n=epview_tabs(idx,tabs);
  for(int i=0;i<n;i++) if(tabs[i]==displayT) return i;
  return -1;
}
static inline int epview_col_pair(int idx,int t,int e) {
  epview_pair(idx,&t,&e);
  return epview_col(idx,t);
}
// Metadata extras/music/agenda use the canonical season associated with the
// selected display season. A display season spanning multiple original
// seasons has no single canonical extras panel: return -1 in that case.
static inline int epview_canonical_season(int idx,int t) {
  if(!epview_mapped(idx)) return t;
  int original=-1;
  for(int i=0,n=cat_n_episodios(idx);i<n;i++) {
    const CatEp *e=cat_episodio(idx,i);
    if(!e || epview_t(e)!=t) continue;
    if(original>=0 && original!=e->temporada) return -1;
    original=e->temporada;
  }
  return original;
}
// Exactly the original pairs belonging to the presentation season. A count
// query (out==NULL) follows the same path as the later write to the trackers.
static inline int epview_season_pairs(int idx,int dt,int agT,int agE,VistoPar *out,int max) {
  int count=0;
  if(!epview_mapped(idx)) return 0;
  for(int i=0,n=cat_n_episodios(idx);i<n;i++) {
    const CatEp *e=cat_episodio(idx,i);
    if(!e || epview_t(e)!=dt || e->episodio<=0) continue;
    if(agT>0 && agE>0 && (e->temporada>agT || (e->temporada==agT && e->episodio>=agE))) continue;
    if(out) { if(count>=max) break; out[count].temporada=(short)e->temporada; out[count].episodio=(short)e->episodio; }
    count++;
  }
  return count;
}
#endif
