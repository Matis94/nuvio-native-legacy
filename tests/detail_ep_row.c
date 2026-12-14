// Fast, headless regression for the production episode-row index, viewport
// and focus animation. No graphics, network, or metadata fixtures needed.
#include "detail_ep_row.h"
#include "focus.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static CatEp eps[CAT_EP_MAX];
static CatItem item;
static int count, calls, animeOn, tvOn;
static unsigned ver = 1, items = 1;

const CatItem *cat_item(int i) { return i == 0 ? &item : NULL; }
int cat_n_episodios(int i) { return i == 0 ? count : 0; }
const CatEp *cat_episodio(int i, int j) {
  calls++;
  return i == 0 && j >= 0 && j < count ? &eps[j] : NULL;
}
unsigned cat_versao_episodios(void) { return ver; }
int ajustes_ep_correction(void) { return tvOn; }
int ajustes_ep_correction_anime(void) { return animeOn; }

static void refresh(DetailEpRow *r, int tab) {
  if (detail_ep_row_current(r, 0, tab, ver, items, tvOn, animeOn)) return;
  int tabs[CAT_TEMP_MAX], nt=epview_tabs(0,tabs), t = nt ? tabs[tab] : tab + 1;
  detail_ep_row_build(r, 0, tab, t, nt != 0, epview_mapped(0), ver, items, tvOn, animeOn);
}

static void fixture(int n) {
  memset(eps,0,sizeof eps); memset(&item,0,sizeof item);
  count=n; ver++; items++;
  item.nTemporadas=1; item.temporadas[0]=1;
  for (int i=0;i<n;i++) {
    eps[i].temporada=1; eps[i].episodio=i+1;
    snprintf(eps[i].vid, sizeof eps[i].vid, "kitsu:100:%d",i+1);
  }
}

static void check_window(int n, float w, float step, float viewport, float scroll, float margin) {
  const float origin=64;
  DetailEpWindow win=detail_ep_window(n,origin,scroll,step,w,viewport,margin);
  assert(win.first>=0 && win.end<=n && win.first<=win.end);
  assert(win.end-win.first <= (int)ceilf((viewport+w+2*margin)/step)+3);
  for(int i=0;i<n;i++) {
    float x=origin+i*step-scroll;
    if(x<=viewport+margin && x+w>=-margin)
      assert(i>=win.first && i<win.end);
  }
}

int main(void) {
  static DetailEpRow row={.item=-1};
  static DetailEpFocus focus;
  int counts[]={0,1,10,240,241,1421,CAT_EP_MAX};
  for (unsigned k=0;k<sizeof counts/sizeof counts[0];k++) {
    fixture(counts[k]); refresh(&row,0);
    assert(row.count==counts[k]);
    for(int j=0;j<row.count;j++) assert(row.absolute[j]==j);
    calls=0;
    for(int j=0;j<10000;j++) refresh(&row,0);
    assert(calls==0); // stable frame and focus reads do not rescan the catalog
    items++; refresh(&row,0);
    assert(row.count==counts[k] && calls<10); // unrelated progress write
  }

  fixture(1421); refresh(&row,0);
  // Canonical identity of the final card is unchanged and not clipped.
  assert(!strcmp(cat_episodio(0,row.absolute[1420])->vid,"kitsu:100:1421"));
  int cols[]={1421}; Foco nav; focus_iniciar(&nav,1,cols);
  nav.coluna=239; focus_mover(&nav,1,0); assert(nav.coluna==240);
  for(int i=240;i<1420;i++) focus_mover(&nav,1,0);
  assert(nav.coluna==1420); focus_mover(&nav,1,0); assert(nav.coluna==1420);
  detail_ep_focus_tick(&focus,239,row.count,1.0f/60,20,20);
  assert(focus.count==1 && focus.value[239]>0);
  for(int i=240;i<=1420;i++) {
    detail_ep_focus_tick(&focus,i,row.count,1.0f/60,20,20);
    assert(focus.count<32);
  }
  for(int i=0;i<120;i++) detail_ep_focus_tick(&focus,1420,row.count,1.0f/60,20,20);
  assert(focus.count==1 && focus.value[1420]>.99f && focus.value[240]==0);
  anim_politica_reduzida=1;
  detail_ep_focus_tick(&focus,1100,row.count,1.0f/60,20,20);
  assert(focus.count==1 && focus.value[1100]==1 && focus.value[1420]==0);
  detail_ep_focus_tick(&focus,-1,0,1.0f/60,20,20);
  assert(focus.count==0 && focus.value[1100]==0);
  anim_politica_reduzida=0;

  // Realistic 1080p card sizes, first/middle/last episode, including during scroll.
  for(int size=0;size<3;size++) {
    float w=420+110*size, step=w+24;
    for(int col=0;col<1421;col+=11)
      check_window(1421,w,step,1920,col*step+13.2f,25);
    check_window(1421,w,step,1920,1420*step,25);
  }
  check_window(1421,420,444,1920,0,25);
  check_window(CAT_EP_MAX,420,444,1920,(CAT_EP_MAX-1)*444.0f,25);
  check_window(0,420,444,1920,0,25);
  assert(detail_ep_window(1421,64,1000*444.0f,444,420,1920,25).first>990);

  // Same title and count, new episode data: the cache must rebuild. The
  // title's canonical Kitsu IDs stay intact when the view is split into tabs.
  for(int i=0;i<count;i++) {
    eps[i].displayAnime=1; eps[i].displayT=i/62+1; eps[i].displayE=i%62+1;
  }
  ver++; animeOn=1; refresh(&row,22);
  assert(row.season==23 && row.count==57 && row.absolute[0]==1364);
  assert(row.absolute[row.count-1]==1420);
  animeOn=0; refresh(&row,0);
  assert(row.count==1421 && row.absolute[1420]==1420);
  count=0; ver++; refresh(&row,0); assert(row.count==0);
  fixture(12); refresh(&row,0); assert(row.count==12);

  // Specials remain in their own tab, not the regular season.
  item.nTemporadas=2; item.temporadas[0]=1; item.temporadas[1]=0;
  eps[0].temporada=0; eps[1].temporada=0; ver++; items++;
  refresh(&row,1); assert(row.count==2 && row.absolute[1]==1);
  refresh(&row,0); assert(row.count==10 && row.absolute[0]==2);
  DetailEpSummary s={.item=-1};
  assert(!detail_ep_summary_current(&s,&row,3,0,0,0));
  detail_ep_summary_begin(&s,&row,3,0,0,0);
  assert(detail_ep_summary_current(&s,&row,3,0,0,0));
  assert(!detail_ep_summary_current(&s,&row,4,0,0,0));
  assert(!detail_ep_summary_current(&s,&row,3,1,10,0));
  refresh(&row,1);
  assert(!detail_ep_summary_current(&s,&row,3,0,0,0));
  printf("PASS: 1421/2400 episodes, viewport-bounded work, full focus navigation, mapping, sync, specials, summary cache; UI state %zu bytes\n",sizeof row+sizeof focus);
}
