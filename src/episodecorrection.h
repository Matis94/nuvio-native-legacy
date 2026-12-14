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
#endif
