// The card shows only the formatter's own lines (owner 05/12, as NuvioTV): the
// supplied filename is never appended, inside or past the line window, and the
// source metadata is left untouched. Uses the real parser and normalization.
#include "../src/streams.c"
#include <assert.h>
// Standard icon style, with every formatter PNG present.
int ajustes_fonte_icones_minimalista(void) { return 0; }
int gfx_icone_existe(const char *nome) { return nome && nome[0]; }
static int temLinha(const LinhaAddon *b, int n, const char *txt) {
  for (int i = 0; i < n; i++) for (int j = 0; j < b[i].n; j++)
    if (strstr(pecaAddonTexto(&b[i], j), txt)) return 1;
  return 0;
}
int main(void) {
  static Stream s;
  static LinhaAddon body[FOLHA_ADDON_LINHAS];
  // Fourteen formatter lines then the filename: the window keeps the first
  // twelve and nothing replaces the last one with the file.
  memset(s.arquivo,'A',850);strcpy(s.arquivo+850,".Full.Filename.End.mkv");
  for(int i=0;i<14;i++){char line[32];snprintf(line,sizeof line,"Metadata line %d\n",i);strcat(s.descricao,line);}
  strcat(s.descricao,s.arquivo);
  int n=linhasAddon(&s,body,FOLHA_ADDON_LINHAS);
  assert(n==FOLHA_ADDON_LINHAS && linhasAddonContar(&s)==FOLHA_ADDON_LINHAS);
  assert(!strcmp(pecaAddonTexto(&body[n-1],0),"Metadata line 11"));
  assert(!temLinha(body,n,".Full.Filename.End.mkv"));
  // A formatter that writes the filename itself still shows all of it.
  snprintf(s.descricao,sizeof s.descricao,"📁 %s",s.arquivo);
  n=linhasAddon(&s,body,FOLHA_ADDON_LINHAS);
  assert(n==1 && !strcmp(pecaAddonTexto(&body[0],0),s.arquivo));
  assert(body[0].ic[0] && !strcmp(body[0].ic[0],"formatador/tw_1f4c1"));
  const char *file="The.Lord.of.the.Rings.2001.Extended.2160p.TrueHD.Atmos.mkv";
  for(int space=0;space<2;space++) {
    snprintf(s.arquivo,sizeof s.arquivo,"[Cloud]%s%s",space?" ":"",file);
    snprintf(s.descricao,sizeof s.descricao,"🎬 %s\n🎧 TrueHD Atmos 7.1\n💾 155.48 GB 🏷️ Cloud",file);
    strcpy(s.url,"https://fixture.invalid/cloud-source.mkv");
    strcpy(s.bingeGroup,"cloud-release");
    Stream original=s;
    n=linhasAddon(&s,body,FOLHA_ADDON_LINHAS);
    assert(n==3 && linhasAddonContar(&s)==3);
    assert(!strcmp(pecaAddonTexto(&body[0],0),file));
    assert(!memcmp(&s,&original,sizeof s));
    // A formatter without the filename: no file line is added under it.
    strcpy(s.descricao,"🎧 TrueHD Atmos 7.1\nCloud");
    n=linhasAddon(&s,body,FOLHA_ADDON_LINHAS);
    assert(n==2 && linhasAddonContar(&s)==2);
    assert(!temLinha(body,n,".mkv"));
  }
  strcpy(s.arquivo,"Movie.[Cloud].mkv");strcpy(s.descricao,"Movie.mkv");
  assert(linhasAddon(&s,body,FOLHA_ADDON_LINHAS)==1);
  assert(linhasAddonContar(&s)==1);
  s.descricao[0]=0;   // an empty description: the card keeps just its name
  assert(linhasAddon(&s,body,FOLHA_ADDON_LINHAS)==0 && linhasAddonContar(&s)==0);
  puts("PASS: formatter cards show only the formatter's lines, never an appended filename");
  puts("PASS: a filename written by the formatter is kept whole; source metadata unchanged");
}
