#include "ajustes.h"
#define NV_WEBOS 1
#include "../src/ajustes.c"
#include <assert.h>
#include <unistd.h>
// Platform notification boundary; the host fixture does not query a TV.
void avisos_tv_linha(char *line,size_t cap,char *model,size_t model_cap) {
  if(cap)line[0]=0;if(model_cap)model[0]=0;
}
static void key(SDL_Keycode k) { assert(uxEvento(k)); }
static void open_buffer(void) { uxAbrirEditor(AJ_BUFFER);assert(uxEditor==1); }
static void focus_row(int row) {
  while (uxBufferLinha < row) key(SDLK_DOWN);
  while (uxBufferLinha > row) key(SDLK_UP);
  assert(!uxRodape && !uxBufferEscolhendo && uxBufferLinha == row);
}
static void choose(int choice) {
  assert(uxBufferEscolhendo);
  while (uxPendente < choice) key(SDLK_DOWN);
  while (uxPendente > choice) key(SDLK_UP);
}
int main(void) {
  char dir[]="/tmp/nuvio-buffer-settings-XXXXXX";assert(mkdtemp(dir));
  assert(SDL_Init(SDL_INIT_TIMER)==0);setenv("NUVIO_DADOS",dir,1);
  dados_iniciar(dir);snprintf(dirAjustes,sizeof dirAjustes,"%s",dir);ajustes_iniciar();
  assert(gravar());assert(!ajustes_buffer_dados());
  assert(!ajustes_lembrar_perfil() && valorPadrao[AJ_REMEMBER_PROFILE]==1);
  assert(AJ_REMEMBER_PROFILE==AJ_BUFFER_CONVERSION_CONNECTIONS+1);
  assert(AJ_SOURCE_BADGE_POSITION==AJ_REMEMBER_PROFILE+1);
  assert(AJ_SHOW_SKIP_INTRO==AJ_SOURCE_BADGE_POSITION+1);
  assert(AJ_SHOW_SKIP_RECAP==AJ_SHOW_SKIP_INTRO+1);
  assert(AJ_SHOW_SKIP_CREDITS==AJ_SHOW_SKIP_RECAP+1);
  assert(AJ_EXT_AUDIO==AJ_SHOW_SKIP_CREDITS+1);
  assert(AJ_EXT_AUDIO_BUFOR==AJ_EXT_AUDIO_ORDEM+1);
  assert(!strcmp(CHAVE[AJ_REMEMBER_PROFILE],"rememberLastProfileLocal"));
  assert(ajustes_escopo(AJ_REMEMBER_PROFILE)==ESC_TV && !dePerfil(AJ_REMEMBER_PROFILE));
  assert(!ajustePortavel(AJ_REMEMBER_PROFILE) && !ajusteAparelho(AJ_REMEMBER_PROFILE));
  int seen=0;
  for(unsigned i=0;i<sizeof TELA/sizeof *TELA;i++)
    if(TELA[i].tipo==IT_OPC && TELA[i].op==AJ_REMEMBER_PROFILE) seen++;
  assert(seen==1 && ajCenaSecao(AJ_REMEMBER_PROFILE)==AJC_CON_PERFIS);
  assert(!ajustes_selos_embaixo() && valorPadrao[AJ_SOURCE_BADGE_POSITION]==0);
  assert(!strcmp(CHAVE[AJ_SOURCE_BADGE_POSITION],"sourceBadgePositionLocal"));
  assert(ajustes_escopo(AJ_SOURCE_BADGE_POSITION)==ESC_PERFIL_LOCAL);
  assert(!ajustePortavel(AJ_SOURCE_BADGE_POSITION) && !ajusteAparelho(AJ_SOURCE_BADGE_POSITION));
  int badgeSeen=0;
  for(unsigned i=0;i<sizeof TELA/sizeof *TELA;i++)
    if(TELA[i].tipo==IT_OPC && TELA[i].op==AJ_SOURCE_BADGE_POSITION) badgeSeen++;
  assert(badgeSeen==1);
  int sourceView=valor[AJ_FONTE_TEXTO];
  assert(definirValorDireto(AJ_FONTE_TEXTO,1));
  assert(definirValorDireto(AJ_SOURCE_BADGE_POSITION,1));
  valor[AJ_SOURCE_BADGE_POSITION]=0;ajustes_dir(dir);assert(ajustes_selos_embaixo());
  assert(definirValorDireto(AJ_SOURCE_BADGE_POSITION,0));
  valor[AJ_SOURCE_BADGE_POSITION]=1;ajustes_dir(dir);assert(!ajustes_selos_embaixo());
  assert(definirValorDireto(AJ_FONTE_TEXTO,sourceView));

  assert(definirValorDireto(AJ_REMEMBER_PROFILE,0));
  valor[AJ_REMEMBER_PROFILE]=1;ajustes_dir(dir);assert(ajustes_lembrar_perfil());
  assert(definirValorDireto(AJ_REMEMBER_PROFILE,1));
  valor[AJ_REMEMBER_PROFILE]=0;ajustes_dir(dir);assert(!ajustes_lembrar_perfil());

  assert(ajustes_buffer_native_connections()==1 && ajustes_buffer_conversion_connections()==1);
  assert(ajustes_buffer_conversion_stream());
  assert(!uxDiferente(AJ_BUFFER));
  assert(ajustes_escopo(AJ_BUFFER_NATIVE_CONNECTIONS)==ESC_TV && ajustes_escopo(AJ_BUFFER_CONVERSION_CONNECTIONS)==ESC_TV);
  assert(!ajustePortavel(AJ_BUFFER_NATIVE_CONNECTIONS) && !ajusteAparelho(AJ_BUFFER_NATIVE_CONNECTIONS));
  for(int native=1;native<=4;native++)for(int conversion=1;conversion<=4;conversion++) {
    assert(definirValorDireto(AJ_BUFFER_NATIVE_CONNECTIONS,native-1));
    assert(definirValorDireto(AJ_BUFFER_CONVERSION_CONNECTIONS,conversion-1));
    ajustes_dir(dir);
    assert(ajustes_buffer_native_connections()==native && ajustes_buffer_conversion_connections()==conversion);
  }
  /* "Standard (1)": one continuous request (Tizen method). */
  assert(!ajustes_buffer_conversion_stream());
  assert(definirValorDireto(AJ_BUFFER_CONVERSION_CONNECTIONS,0));
  ajustes_dir(dir);
  assert(ajustes_buffer_conversion_stream() && ajustes_buffer_conversion_connections()==1);
  assert(definirValorDireto(AJ_BUFFER_NATIVE_CONNECTIONS,0));
  assert(definirValorDireto(AJ_BUFFER_CONVERSION_CONNECTIONS,1));
  assert(!ajustes_buffer_conversion_stream());
  // Every selector opens on its saved value, commits only on OK and returns to the same row.
  for (int row = 0; row < 3; row++) {
    int op = uxBufferOps[row];
    for (int value = 0; value < 4; value++) {
      open_buffer(); focus_row(row); key(SDLK_RETURN);
      int saved = valor[op];
      assert(uxBufferEscolhendo && uxPendente == saved);
      choose(value);
      assert(valor[op] == saved);
      key(SDLK_RETURN);
      assert(uxEditor == 1 && uxOp == AJ_BUFFER && uxBufferLinha == row && !uxBufferEscolhendo);
      assert(valor[op] == value);
      key(SDLK_AC_BACK);
      ajustes_dir(dir); assert(valor[op] == value);
    }
    open_buffer(); focus_row(row); key(SDLK_RETURN);
    choose(0); key(SDLK_AC_BACK);
    assert(uxEditor && uxBufferLinha == row && !uxBufferEscolhendo && valor[op] == 3);
    key(SDLK_AC_BACK); assert(!uxEditor);
  }

  // The pointer follows the same selection and commit path for both connection menus.
  open_buffer();
  ajPontBufferAtivar(1, 0); assert(uxBufferLinha == 1 && uxBufferEscolhendo);
  ajPontBufferValor(1, 0); assert(uxPendente == 1 && ajustes_buffer_native_connections() == 4);
  ajPontBufferSalvar(1, 0); assert(!uxBufferEscolhendo && ajustes_buffer_native_connections() == 2);
  assert(ajustes_buffer_conversion_connections() == 4 && ajustes_buffer_preset() == 3);
  ajPontBufferAtivar(2, 0); ajPontBufferSalvar(0, 0);
  assert(ajustes_buffer_conversion_stream() && ajustes_buffer_preset() == 3);
  key(SDLK_AC_BACK);

  char goodDir[sizeof dirAjustes];
  memcpy(goodDir, dirAjustes, sizeof goodDir);
  for (int row = 0; row < 3; row++) {
    int op = uxBufferOps[row], saved = valor[op];
    open_buffer(); focus_row(row); key(SDLK_RETURN); choose(saved == 0 ? 1 : 0);
    snprintf(dirAjustes, sizeof dirAjustes, "/dev/null/not-a-directory");
    key(SDLK_RETURN);
    assert(uxEditor && uxBufferEscolhendo && uxBufferLinha == row && valor[op] == saved);
    memcpy(dirAjustes, goodDir, sizeof goodDir);
    key(SDLK_AC_BACK); key(SDLK_AC_BACK);
  }

  assert(AJ_BUFFER_DADOS == AJ_MP4_BD_TEST - 3);
  assert(!strcmp(CHAVE[AJ_PLAYBACK_HUD], "playbackHudLocal"));
  assert(!strcmp(CHAVE[AJ_PLAYBACK_HUD_GREEN], "playbackHudGreenShortcutLocal"));
  open_buffer(); focus_row(3);
  for (int row = 3; row < UX_BUFFER_LINHAS; row++) {
    int op = uxBufferOps[row];
    assert(uxBufferLinha == row && !lig(op));
    assert(ajustes_escopo(op) == ESC_TV && !ajustePortavel(op) && !ajusteAparelho(op));
    key(SDLK_RETURN); assert(uxEditor && !uxBufferEscolhendo && lig(op));
    ajustes_dir(dir); assert(lig(op));
    key(SDLK_DOWN);
  }
  assert(uxRodape && uxBufferLinha == 5);
  key(SDLK_UP); assert(!uxRodape && uxBufferLinha == 5);
  ajPontBufferAtivar(4, 0); assert(!ajustes_playback_hud() && ajustes_playback_hud_green());
  ajPontBufferAtivar(4, 0); assert(ajustes_playback_hud());
  focus_row(5); key(SDLK_DOWN); key(SDLK_RETURN);
  assert(uxRestaurar && !uxConfirmar);
  key(SDLK_AC_BACK); assert(!uxRestaurar && ajustes_playback_hud());
  key(SDLK_RETURN); key(SDLK_LEFT);
  snprintf(dirAjustes, sizeof dirAjustes, "/dev/null/not-a-directory");
  key(SDLK_RETURN);
  assert(uxEditor && uxRestaurar && ajustes_buffer_preset() == 3 && ajustes_buffer_dados());
  assert(ajustes_playback_hud() && ajustes_playback_hud_green());
  assert(ajustes_buffer_native_connections() == 2 && ajustes_buffer_conversion_connections() == 1);
  memcpy(dirAjustes, goodDir, sizeof goodDir); key(SDLK_RETURN);
  assert(!uxEditor && !uxDiferente(AJ_BUFFER));
  assert(!ajustes_buffer_dados() && !ajustes_playback_hud() && !ajustes_playback_hud_green());

  for (int row = 3; row < UX_BUFFER_LINHAS; row++) {
    open_buffer(); focus_row(row);
    snprintf(dirAjustes, sizeof dirAjustes, "/dev/null/not-a-directory");
    key(SDLK_RETURN); assert(!lig(uxBufferOps[row]));
    assert(!ajustes_playback_hud_alternar() && !ajustes_playback_hud());
    memcpy(dirAjustes, goodDir, sizeof goodDir); key(SDLK_AC_BACK);
  }

  // An upgrade keeps the other buffer options and ignores the two obsolete keys.
  char legado[512];
  snprintf(legado, sizeof legado, "%s 2\n%s 0\n%s 3\n%s 2\nramOverlayLocal 0\nramGreenShortcutLocal 0\n",
           CHAVE[AJ_BUFFER], CHAVE[AJ_BUFFER_DADOS], CHAVE[AJ_BUFFER_NATIVE_CONNECTIONS],
           CHAVE[AJ_BUFFER_CONVERSION_CONNECTIONS]);
  assert(dados_gravar("ajustes.txt", legado));
  ajustes_dir(dir);
  assert(ajustes_buffer_preset() == 2 && ajustes_buffer_dados());
  assert(ajustes_buffer_native_connections() == 4 && ajustes_buffer_conversion_connections() == 3);
  assert(!ajustes_playback_hud() && !ajustes_playback_hud_green());
  // "Dolby Vision audio output" is gone (owner 27/11): no row, always the original audio.
  valor[AJ_DV_AUDIO_FIXO]=1;assert(ajustes_dv_audio_fixo()==0 && foraDestaPlataforma(AJ_DV_AUDIO_FIXO));
  valor[AJ_DV_AUDIO_FIXO]=0;
#ifdef NV_MP4_BD_TEST
  // Dolby Vision MP4 recovery is always on (owner 27/11); no row of its own.
  assert(foraDestaPlataforma(AJ_MP4_BD_TEST));
  { int antes=valor[AJ_DV7];
    valor[AJ_DV7]=1;assert(ajustes_mp4_bd_test());
    valor[AJ_DV7]=0;assert(ajustes_mp4_bd_test());
    valor[AJ_DV7]=antes; }
#endif
  SDL_Quit();
  puts("PASS Buffer settings: six rows, remote and pointer selection, persistence, legacy keys, restore, and write failure rollback");
  return 0;
}
