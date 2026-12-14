#include "episodecorrection.h"
#include <assert.h>
#include <stdio.h>

static CatEp ep(int t,int e,int id,const char *date,const char *title) {
  CatEp x={0}; x.temporada=t; x.episodio=e; x.tvdbEp=id;
  snprintf(x.dataIso,sizeof x.dataIso,"%s",date);
  snprintf(x.nome,sizeof x.nome,"%s",title);
  return x;
}
int main(void) {
  int map[4], moved;
  CatEp a[]={ep(1,1,11,"2024-01-01","First"),ep(1,2,12,"2024-01-01","Second")};
  CatEp b[]={ep(1,1,11,"2024-01-01","First"),ep(2,1,12,"2024-01-01","Second"),ep(2,2,13,"2024-02-01","Third")};
  assert(epcorr_plan(a,0,b,3,map,&moved) && !moved);
  assert(epcorr_plan(a,2,b,3,map,&moved) && moved && map[1]==1);
  assert(!epcorr_plan(b,3,a,2,map,&moved));
  b[1].temporada=1; b[1].episodio=2;
  assert(epcorr_plan(a,2,b,3,map,&moved) && !moved);
  b[1].tvdbEp=999; assert(!epcorr_plan(a,2,b,3,map,&moved));
  b[1].tvdbEp=0; assert(epcorr_plan(a,2,b,3,map,&moved) && !moved);
  b[1].nome[0]=0; assert(!epcorr_plan(a,2,b,3,map,&moved));
  b[1]=ep(1,2,0,"2024-01-01","Second");
  b[2]=ep(2,1,0,"2024-01-01","Second");
  assert(!epcorr_plan(a,2,b,3,map,&moved));
  b[1].tvdbEp=12; b[2].tvdbEp=12;
  assert(!epcorr_plan(a,2,b,3,map,&moved));
  puts("episode_correction: PASS");
  return 0;
}
