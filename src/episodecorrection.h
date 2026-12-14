#ifndef NV_EPISODECORRECTION_H
#define NV_EPISODECORRECTION_H

#include "catalogo.h"
#include <string.h>
#include <ctype.h>

// Compare actual identities, never the numeric id derived from the season
// and episode. Exact provider IDs take precedence over any descriptive match.
static int epcorr_same_day(const CatEp *a, const CatEp *b) {
  const char *x = a->dataIso, *y = b->dataIso;
  return strlen(x) >= 10 && strlen(y) >= 10 && x[4] == '-' && x[7] == '-' &&
         y[4] == '-' && y[7] == '-' && !strncmp(x, y, 10);
}
static int epcorr_pair(const CatEp *a, const CatEp *b) {
  return a->temporada == b->temporada && a->episodio == b->episodio;
}
static int epcorr_name(const char *a, const char *b) {
  if (!*a || !*b) return 0;
  while (*a && *b) {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    a++; b++;
  }
  return !*a && !*b;
}
static int epcorr_match(const CatEp *a, const CatEp *b) {
  if (a->tvdbEp > 0 && b->tvdbEp > 0) return a->tvdbEp == b->tvdbEp;
  // An identical date and episode title are evidence; an identical S/E
  // number alone is not, and a date shared by an entire batch is not either.
  if (!epcorr_same_day(a,b) || !epcorr_name(a->nome,b->nome)) return 0;
  // Runtime, when present in both, must also agree. This guards reused titles.
  if (a->duracao[0] && b->duracao[0] && strcmp(a->duracao,b->duracao)) return 0;
  return 1;
}

// Protect against one-season absolute numbering only when the trusted
// reference really has multiple regular seasons and broadly comparable
// coverage. A very sparse reference must not hide a more complete list.
static inline int epcorr_protects_seasons(const CatEp *reference, int nr,
                                 const CatEp *flat, int nf) {
  int seasons=0, last=0, regular=0, flatRegular=0;
  for (int i=0;i<nr;i++) {
    int t=reference[i].temporada, e=reference[i].episodio;
    if (t<0 || e<=0) return 0;
    if (!t) continue;
    if (t!=last) { seasons++; last=t; }
    regular++;
  }
  for (int i=0;i<nf;i++) {
    int t=flat[i].temporada, e=flat[i].episodio;
    if (t<0 || e<=0 || t>1) return 0;
    if (t==1) flatRegular++;
  }
  return seasons>=2 && seasons<=CAT_TEMP_MAX && flatRegular>=regular &&
         regular*3>=flatRegular*2;
}

// A partial multi-season baseline may omit released episodes, or even one
// season. Corroborate its *partition* (not episode identity) against fuller
// independent metadata for the SAME already-verified IMDb title. Count common
// season coverage without pairing different provider episode numbers. A
// completely unrelated/alternate partition must not authorize a replacement.
static inline int epcorr_anime_corroborates(const CatEp *base,int nb,
                                          const CatEp *ref,int nr) {
  int i=0,j=0,common=0,shared=0,regularBase=0,regularRef=0;
  while(i<nb && base[i].temporada==0) i++;
  while(j<nr && ref[j].temporada==0) j++;
  regularBase=nb-i; regularRef=nr-j;
  // Only the missing-reference-episodes case is relaxed. Equal or shorter
  // independent lists are handled by the existing exact-agreement rule.
  if(regularBase<2 || regularRef<=regularBase ||
     regularBase*5<regularRef*4) return 0;
  while(i<nb && j<nr) {
    int bt=base[i].temporada,rt=ref[j].temporada;
    if(bt<=0 || rt<=0) return 0;
    if(bt<rt) { while(i<nb && base[i].temporada==bt) i++; continue; }
    if(rt<bt) { while(j<nr && ref[j].temporada==rt) j++; continue; }
    int ib=i,jb=j;
    while(i<nb && base[i].temporada==bt) i++;
    while(j<nr && ref[j].temporada==rt) j++;
    int a=i-ib,b=j-jb;
    common+=a<b?a:b;
    shared++;
  }
  return shared>=2 && common*5>=regularBase*4;
}

// Match only unique identities in both directions. Numeric pairs and
// generic placeholders alone must never move metadata between episodes.
static inline int epcorr_unique_match(const CatEp *a, int na, const CatEp *b, int nb, int i,
                                      int (*match)(const CatEp *, const CatEp *)) {
  int j=-1;
  for (int k=0;k<nb;k++) {
    if ((a[i].temporada==0)!=(b[k].temporada==0) || !match(a+i,b+k)) continue;
    if (j>=0) return -1;
    j=k;
  }
  if (j<0) return -1;
  for (int k=0;k<na;k++) {
    if (k!=i && (a[k].temporada==0)==(b[j].temporada==0) && match(a+k,b+j)) return -1;
  }
  return j;
}

// A candidate may add real episodes but must not lose a single known one.
// Require one-to-one correspondence in BOTH directions, including specials.
// A moved numeric pair is explicitly reported for the tracking guard.
static int epcorr_plan(const CatEp *base, int nb, const CatEp *cine, int nc,
                       int *map, int *moved) {
  if (nb < 0 || nc <= 0 || nc < nb || !map || !moved) return 0;
  *moved = 0;
  for (int i=0; i<nb; i++) {
    int match=-1, exact=0;
    if (base[i].temporada < 0 || base[i].episodio <= 0) return 0;
    for (int j=0; j<nc; j++) {
      int sameId=base[i].tvdbEp > 0 && cine[j].tvdbEp == base[i].tvdbEp;
      if (cine[j].temporada < 0 || cine[j].episodio <= 0 ||
          ((base[i].temporada == 0) != (cine[j].temporada == 0))) continue;
      if (!epcorr_match(&base[i],&cine[j])) continue;
      if (sameId && !exact) { match=j; exact=1; continue; }
      if (exact && !sameId) continue;
      if (match >= 0) { match=-2; continue; }
      if (match == -2) continue;
      match=j;
    }
    if (match < 0) return 0;
    for (int k=0; k<i; k++) if (map[k] == match) return 0;
    map[i]=match;
    if (!epcorr_pair(&base[i],&cine[match])) *moved=1;
  }
  for (int j=0; j<nc; j++) {
    if (cine[j].temporada < 0 || cine[j].episodio <= 0) return 0;
    for (int k=0; k<j; k++)
      if (epcorr_pair(&cine[j],&cine[k]) ||
          (cine[j].tvdbEp > 0 && cine[j].tvdbEp == cine[k].tvdbEp)) return 0;
  }
  return nc > nb || *moved;
}

// Two presentations with the same complete release sequence can differ only
// in how they divide seasons. In a batch, require consecutive numbered
// titles with a consistent prefix on EACH side (the prefix may be localized).
// Dates alone, or two conflicting provider IDs, are never sufficient evidence.
static int epcorr_title_number(const char *name, size_t *prefix) {
  size_t n = strlen(name), end = n;
  while (n && isdigit((unsigned char)name[n-1])) n--;
  if (!n || n == end || end - n > 4 || !isspace((unsigned char)name[n-1])) return -1;
  *prefix = n;
  int num = 0;
  while (n < end) num = num * 10 + name[n++] - '0';
  return num > 0 ? num : -1;
}
static int epcorr_ordered_batches(const CatEp *a, const CatEp *b, int n, int *map, int *moved) {
  int groups = 0, changes = 0;
  if (n < 2) return 0;
  for (int i=0; i<n;) {
    int end = i+1;
    if (a[i].temporada <= 0 || b[i].temporada <= 0 || !epcorr_same_day(a+i,b+i)) return 0;
    while (end<n && epcorr_same_day(a+i,a+end)) end++;
    int bend=i+1;
    while (bend<n && epcorr_same_day(b+i,b+bend)) bend++;
    if (end!=bend || (i && strncmp(a[i-1].dataIso,a[i].dataIso,10)>=0)) return 0;
    size_t ap=0,bp=0;
    int an=epcorr_title_number(a[i].nome,&ap), bn=epcorr_title_number(b[i].nome,&bp);
    int exact=1;
    for (int k=i;k<end;k++) {
      if (!epcorr_same_day(a+k,b+k) || a[k].temporada<=0 || b[k].temporada<=0 ||
          a[k].episodio<=0 || b[k].episodio<=0) return 0;
      if (a[k].tvdbEp>0 && b[k].tvdbEp>0 && a[k].tvdbEp!=b[k].tvdbEp) return 0;
      // Do not infer an alternate order from weak evidence if an exact ID
      // also appears at any other position in either list.
      for(int j=0;j<n;j++) if (j!=k && ((a[k].tvdbEp>0 && a[k].tvdbEp==b[j].tvdbEp) ||
          (b[k].tvdbEp>0 && b[k].tvdbEp==a[j].tvdbEp))) return 0;
      if (!epcorr_match(a+k,b+k)) exact=0;
    }
    if (!exact) {
      if (an<0 || bn<0 || end-i<2) return 0;
      for (int k=i;k<end;k++) {
        size_t pa=0,pb=0;
        if (epcorr_title_number(a[k].nome,&pa)!=an+k-i || epcorr_title_number(b[k].nome,&pb)!=bn+k-i ||
            pa!=ap || pb!=bp || strncmp(a[k].nome,a[i].nome,ap) || strncmp(b[k].nome,b[i].nome,bp)) return 0;
      }
    }
    for (int k=i;k<end;k++) { map[k]=k; changes |= !epcorr_pair(a+k,b+k); }
    groups++; i=end;
  }
  // A single simultaneous release with numbered placeholder titles could be
  // unrelated ordering; require distinct corroborating release batches.
  if (groups<2 || !changes) return 0;
  *moved=1;
  return 1;
}

// Keep the original list (including every canonical ID) while attaching a
// one-to-one ordered presentation. Reordered entries would change next-up,
// so do not pretend that a visual permutation is just a season split.
static int epcorr_alias(CatEp *base, const CatEp *cine, int n, const int *map) {
  int seasons=0,last=-1,originalSeasons=0,lastOriginal=-1;
  for (int i=0;i<n;i++) {
    if (map[i]!=i || cine[i].temporada<0 || cine[i].episodio<=0) return 0;
    if (i && (cine[i].temporada<cine[i-1].temporada ||
        (cine[i].temporada==cine[i-1].temporada && cine[i].episodio<=cine[i-1].episodio))) return 0;
    if (cine[i].temporada!=last) { last=cine[i].temporada; if (++seasons>CAT_TEMP_MAX) return 0; }
    if (base[i].temporada!=lastOriginal) { lastOriginal=base[i].temporada; originalSeasons++; }
  }
  // A less granular alternative must never hide existing season tabs.
  if(seasons<originalSeasons) return 0;
  for (int i=0;i<n;i++) { base[i].displayT=cine[i].temporada; base[i].displayE=cine[i].episodio; }
  return 1;
}

#endif
