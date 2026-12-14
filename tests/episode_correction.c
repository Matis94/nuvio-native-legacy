#include "episodecorrection.h"
#include "episodeview.h"
#include <assert.h>
#include <stdio.h>

static CatEp ep(int t,int e,int id,const char *date,const char *title) {
  CatEp x={0}; x.temporada=t; x.episodio=e; x.tvdbEp=id;
  snprintf(x.dataIso,sizeof x.dataIso,"%s",date);
  snprintf(x.nome,sizeof x.nome,"%s",title);
  return x;
}
static CatItem item;
static CatEp view[25];
static int view_n;
static unsigned view_rev;
static int view_enabled=1, anime_view_enabled;
int ajustes_ep_correction(void) { return view_enabled; }
int ajustes_ep_correction_anime(void) { return anime_view_enabled; }
const CatItem *cat_item(int idx) { return idx==0 ? &item : NULL; }
int cat_n_episodios(int idx) { return idx==0 ? view_n : 0; }
const CatEp *cat_episodio(int idx,int i) { return idx==0 && i>=0 && i<view_n ? view+i : NULL; }
unsigned cat_versao_episodios(void) { return view_rev; }

static void split_numbering(void) {
  CatEp alt[25]; int map[25],moved, at=0;
  const int sizes[]={5,5,7,8};
  const char *dates[]={"2021-01-08","2021-06-11","2023-10-05","2026-10-23"};
  item.nTemporadas=3; item.temporadas[0]=1; item.temporadas[1]=2; item.temporadas[2]=3;
  for(int s=0;s<4;s++) for(int e=1;e<=sizes[s];e++,at++) {
    int ct=s<2?1:s,ce=s==1?e+5:e;
    char a[48],b[48]; snprintf(a,sizeof a,"Chapitre %d",ce); snprintf(b,sizeof b,"Chapter %d",ce);
    view[at]=ep(ct,ce,0,dates[s],a); alt[at]=ep(s+1,e,0,dates[s],b);
    snprintf(view[at].vid,sizeof view[at].vid,"tt9900001:%d:%d",ct,ce);
  }
  view_n=at; assert(at==25);
  assert(epview_nt(0)==3 && !epview_mapped(0));
  assert(!epcorr_plan(view,25,alt,25,map,&moved));
  assert(epcorr_ordered_batches(view,alt,25,map,&moved) && moved);
  assert(epcorr_alias(view,alt,25,map)); view_rev++;
  assert(epview_mapped(0) && epview_nt(0)==4 && epview_tab(0,3,-1)==4);
  int t=3,e=2; assert(epview_pair(0,&t,&e) && t==4 && e==2);
  assert(epview_col_pair(0,1,6)==1 && epview_col_pair(0,3,2)==3);
  assert(epview_canonical_season(0,2)==1 && epview_canonical_season(0,4)==3);
  assert(view[18].temporada==3 && view[18].episodio==2 && !strcmp(view[18].vid,"tt9900001:3:2"));
  VistoPar pairs[25];
  assert(epview_season_pairs(0,2,0,0,pairs,25)==5);
  for(int i=0;i<5;i++) assert(pairs[i].temporada==1 && pairs[i].episodio==i+6);
  assert(epview_season_pairs(0,4,3,4,pairs,25)==3);
  assert(pairs[0].temporada==3 && pairs[0].episodio==1 && pairs[2].episodio==3);
  // Disabling is immediate even before cached metadata is republished.
  view_enabled=0;
  assert(!epview_mapped(0) && epview_nt(0)==3 && epview_t(view+18)==3 && epview_e(view+18)==2);
  t=3;e=2;assert(!epview_pair(0,&t,&e) && t==3 && e==2);
  view_enabled=1;
  assert(epview_nt(0)==4 && epview_t(view+18)==4);
  // Anime aliases are controlled by the anime switch, never by the TV switch.
  for(int i=0;i<25;i++) view[i].displayAnime=1;
  assert(!epview_mapped(0) && epview_t(view+18)==3);
  view_enabled=0; anime_view_enabled=1;
  assert(epview_nt(0)==4 && epview_t(view+18)==4);
  anime_view_enabled=0;
  assert(!epview_mapped(0) && epview_nt(0)==3);
  view_enabled=1;
  for(int i=0;i<25;i++) view[i].displayAnime=0;
  // Never trust contradictory IDs, swapped chapters or only the date of a batch.
  view[5].tvdbEp=100; alt[5].tvdbEp=101;
  assert(!epcorr_ordered_batches(view,alt,25,map,&moved));
  view[5].tvdbEp=alt[5].tvdbEp=0;
  snprintf(alt[6].nome,sizeof alt[6].nome,"Chapter 9");
  assert(!epcorr_ordered_batches(view,alt,25,map,&moved));
  snprintf(alt[6].nome,sizeof alt[6].nome,"Chapter 7");
  for(int i=0;i<25;i++) view[i].displayE=view[i].displayT=0;
  view_rev++; assert(!epview_mapped(0) && epview_nt(0)==3);
  t=3;e=2;assert(!epview_pair(0,&t,&e) && t==3 && e==2);
}
static void protect_flat_numbering(void) {
  CatEp ref[]={ep(0,1,99,"2024-01-01","Special"),ep(1,1,11,"2024-01-01","First"),
    ep(1,2,12,"2024-01-02","Second"),ep(2,1,13,"2024-01-03","Third"),ep(2,2,14,"2024-01-04","Fourth")};
  CatEp flat[]={ep(1,1,11,"2024-01-01","Translated first"),ep(1,2,12,"2024-01-02","Second"),
    ep(1,3,13,"2024-01-03","Translated third"),ep(1,4,14,"2024-01-04","Fourth"),
    ep(1,5,15,"2024-01-05","Fifth")};
  assert(epcorr_protects_seasons(ref,5,flat,5));
  assert(epcorr_unique_match(ref,5,flat,5,0,epcorr_match)==-1);
  assert(epcorr_unique_match(ref,5,flat,5,3,epcorr_match)==2);
  // Conflicting IDs do not match just because the date and title do.
  flat[2].tvdbEp=22; snprintf(flat[2].nome,sizeof flat[2].nome,"Third");
  assert(epcorr_unique_match(ref,5,flat,5,3,epcorr_match)==-1);
  flat[2].tvdbEp=13; flat[4].tvdbEp=13;
  assert(epcorr_unique_match(ref,5,flat,5,3,epcorr_match)==-1);
  flat[4].tvdbEp=15; flat[4].temporada=3;
  assert(!epcorr_protects_seasons(ref,5,flat,5));
  flat[4].temporada=1;
  assert(!epcorr_protects_seasons(ref,3,flat,5));
  CatEp sparse[]={ref[1],ref[3]};
  assert(!epcorr_protects_seasons(sparse,2,flat,5));
}
static void corroborate_incomplete_anime(void) {
  CatEp base[8],ref[10],alternate[10];
  int w=0;
  for(int t=1;t<=2;t++) for(int e=1;e<=5;e++) {
    ref[(t-1)*5+e-1]=ep(t,e,0,"2024-01-01","Title");
    if(e!=3) base[w++]=ref[(t-1)*5+e-1];
    alternate[(t-1)*5+e-1]=ep(t+3,e,0,"2024-01-01","Title");
  }
  assert(w==8 && epcorr_anime_corroborates(base,8,ref,10));
  assert(!epcorr_anime_corroborates(base,7,ref,10));
  assert(!epcorr_anime_corroborates(base,8,alternate,10));
  assert(!epcorr_anime_corroborates(ref,10,base,8));
  assert(!epcorr_anime_corroborates(base,8,base,8));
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
  split_numbering();
  protect_flat_numbering();
  corroborate_incomplete_anime();
  puts("episode_correction: PASS");
  return 0;
}
