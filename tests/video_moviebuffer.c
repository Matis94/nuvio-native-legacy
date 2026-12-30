/* Real native buffer reporting and shutdown, using the existing bus fixture. */
#define main video_acb_fixture_main
#include "video_acb_lg.c"
#undef main
void dts_engine_cancel(DtsEngine *engine) { (void)engine; }
void capmkv_zerar(void) {}
static int test_fel_enabled;
static atomic_int fel_probes, fel_probe_cancelled;

int ajustes_dv_fel(void) { return test_fel_enabled; }

int dts_engine_probe_mp4_fel(const char *url,const char *headers,volatile int *cancel) {
  assert(!strcmp(headers,"X-Test: FEL"));
  atomic_fetch_add(&fel_probes,1);
  if (strstr(url,"cancel")) {
    while (!__atomic_load_n(cancel,__ATOMIC_RELAXED)) SDL_Delay(1);
    atomic_store(&fel_probe_cancelled,1);
    return 0;
  }
  return strstr(url,"p7")!=NULL;
}

static void check_fel_probe(void) {
  ligado=1;
  falhou=terminou=dtsTentou=semDVForcado=0;
  mp4FelProbeEnabled=1;
  fonteMp4=0;
  strcpy(cabsHttp,"X-Test: FEL");

  strcpy(urlAtual,"https://fixture.invalid/p7.mp4");
  assert(!mp4FelProbePump() && !mp4FelJob); /* Setting off. */
  test_fel_enabled=1;
  strcpy(urlAtual,"https://fixture.invalid/p7.mkv");
  assert(!mp4FelProbePump() && !mp4FelJob);
  assert(!atomic_load(&fel_probes));

  strcpy(urlAtual,"https://fixture.invalid/p8.mp4");
  for (int i=0; mp4FelProbePump(); i++) { assert(i<2000); SDL_Delay(1); }
  assert(!mp4FelSelected && atomic_load(&fel_probes)==1);

  mp4FelProbeChecked=0;
  strcpy(urlAtual,"https://fixture.invalid/p7");
  eventoPayload("{\"sourceInfo\":{\"container\":\"MP4\"}}",sessao);
  for (int i=0; mp4FelProbePump(); i++) { assert(i<2000); SDL_Delay(1); }
  assert(mp4FelSelected && atomic_load(&fel_probes)==2);

  mp4FelProbeChecked=mp4FelSelected=0;
  strcpy(urlAtual,"https://fixture.invalid/cancel.mp4");
  assert(mp4FelProbePump());
  pararSessao();
  for (int i=0; !atomic_load(&fel_probe_cancelled); i++) { assert(i<2000); SDL_Delay(1); }
  assert(!mp4FelJob && !mp4FelSelected && atomic_load(&fel_probes)==3);
  mp4FelProbeEnabled=test_fel_enabled=ligado=0;
  cabsHttp[0]=urlAtual[0]=0;
}
static int loads;
static char loaded[NV_MEDIA_URL_MAX + 4096];
static int native_opacity, opacity_calls;
static int fake_buffer_load(LSHandle *h,const char *uri,const char *payload,
                            Filtro cb,void *ctx,unsigned long *token,void *error) {
  (void)h;(void)cb;(void)ctx;(void)token;(void)error;
  if (strstr(uri,"/setSubtitleCharacterOpacity")) {
    const char *value=strstr(payload,"\"charOpacity\":");assert(value);
    assert(sscanf(value,"\"charOpacity\":%d",&native_opacity)==1);
    opacity_calls++;return 1;
  }
  if (!strstr(uri,"/load")) return 1;
  loads++;
  snprintf(loaded,sizeof loaded,"%s",payload);return 1;
}
static void pending(unsigned id) {
  bufferLoad.session=id;
  snprintf(bufferLoad.source,sizeof bufferLoad.source,"https://fixture.invalid/movie.mkv");
  snprintf(bufferLoad.proxy,sizeof bufferLoad.proxy,"http://127.0.0.1:1234/movie.mkv");
  bufferLoad.dolby[0]=0;
}
static void check_buffer_hud(void) {
  const int64_t mib = 1024 * 1024;
  const int presets[] = {64, 128, 256};
  const double ahead[] = {9.3, 15.7, 28.5};
  VideoHudInfo hud;
  posSeg = 100;
  bufferSeg = 102.9;
  durSeg = 5120;
  movie_active = 1;
  movie_snapshot = (DtsBufferInfo){ .total = 50 * 1024 * mib };
  for (size_t i = 0; i < sizeof presets / sizeof *presets; ++i) {
    movie_snapshot.capacity_bytes = presets[i] * mib;
    movie_snapshot.ready_bytes = movie_snapshot.capacity_bytes;
    movie_snapshot.contiguous_bytes = movie_snapshot.ready_bytes;
    video_fel_hud(&hud);
    assert(hud.buffer_estimated && fabs(hud.buffered - ahead[i]) < .001);
  }
  movie_snapshot.contiguous_bytes = 16 * mib;
  video_fel_hud(&hud);
  assert(hud.buffer_estimated && fabs(hud.buffered - 4.5) < .001);
  bufferSeg = 0;
  video_fel_hud(&hud);
  assert(hud.buffer_estimated && fabs(hud.buffered - 1.6) < .001);
  bufferSeg = 102.9;
  seekView.active = 1;
  video_fel_hud(&hud);
  assert(!hud.buffer_estimated && hud.buffered == 0);
  seekView.active = 0;
  movie_active = -1;
  video_fel_hud(&hud);
  assert(!hud.buffer_estimated && fabs(hud.buffered - 2.9) < .001);

  eventoPayload("{\"videoInfo\":{\"hdrType\":\"DolbyVision\",\"codec\":\"dvhe.05.06\"}}", sessao);
  video_fel_hud(&hud);
  assert(hud.dv_profile == 5 && !strcmp(hud.hdr, "DolbyVision"));
  eventoPayload("{\"videoInfo\":{\"hdrType\":\"DolbyVision\",\"dolbyVisionProfile\":8}}", sessao);
  video_fel_hud(&hud);
  assert(hud.dv_profile == 8 && !strcmp(hud.hdr, "DolbyVision"));
  eventoPayload("{\"videoInfo\":{\"hdrType\":\"HDR10\"}}", sessao);
  video_fel_hud(&hud);
  assert(!hud.dv_profile && !strcmp(hud.hdr, "HDR10"));

  nativeHudDvProfile = 0;
  vidCodec[0] = 0;
  nativeHudMkv.session = sessao;
  nativeHudMkv.profile = 5;
  eventoPayload("{\"videoInfo\":{\"hdrType\":\"DolbyVision\"}}", sessao);
  video_fel_hud(&hud);
  assert(hud.dv_profile == 5 && !strcmp(hud.hdr, "DolbyVision"));

  eventoPayload("{\"videoInfo\":{\"hdrType\":\"none\",\"codec\":\"video/x-h265\"}}", sessao);
  video_fel_hud(&hud);
  assert(!hud.hdr[0]); // HEVC and a Dolby Vision P5 file alone do not prove HDR10.
  nativeHudMkv.hdr10_base = hud_mkv_hdr10_base(&(MkvFaixa){.dvPerfil=7,.dvCompat=6,.dvBl=1});
  video_fel_hud(&hud);
  assert(!hud.dv_profile && !strcmp(hud.hdr, "HDR10"));
  semDVForcado = 1;
  video_fel_hud(&hud);
  assert(!hud.hdr[0]);
  semDVForcado = 0;
  nativeHudMkv.session = sessao - 1;
  video_fel_hud(&hud);
  assert(!hud.hdr[0]);
  nativeHudMkv.session = sessao;
  nativeHudMkv.profile = 0;
  nativeHudMkv.hdr10_base = hud_mkv_hdr10_base(&(MkvFaixa){.transferencia=16,.matriz=9});
  video_fel_hud(&hud);
  assert(!hud.dv_profile && !strcmp(hud.hdr, "HDR10"));
}
static void check_resume_dolby_hud(void) {
  VideoHudInfo hud;
  dtsSessao = (DtsPlayback *)(uintptr_t)1;
  dtsModoDv = 1;
  dvMkvPerfil = 7;
  converterResumeRequested = 1;
  felHudFrameReady = felHudResumeConfirmed = 0;
  viuVideo = 0;
  strcpy(vidHdr, "none");

  assert(logDtsStage("{\"dtsStage\":{\"name\":\"fel-load\",\"detail\":\"SHVC/FEL\"}}"));
  video_fel_hud(&hud);
  assert(hud.dv_checking && hud.fel_active);

  /* The first Load and guessed profile must not publish the playback mode. */
  felHudMedia.dv_profile = 8;
  felHudMedia.dv_compatibility = 1;
  strcpy(vidHdr, "DolbyVision");
  viuVideo = 1;
  video_fel_hud(&hud);
  assert(hud.dv_checking && hud.fel_active);

  /* On MEL, wait for the fresh Dolby Vision videoInfo from the P8.1 Load. */
  dvFelMel = 1;
  viuVideo = 0;
  video_fel_hud(&hud);
  assert(hud.dv_checking && !hud.fel_active);
  viuVideo = 1;
  video_fel_hud(&hud);
  assert(!hud.dv_checking && !hud.fel_active && hud.dv_profile == 8);
  viuVideo = 0;
  video_fel_hud(&hud);
  assert(!hud.dv_checking); /* A later seek cannot restart the HUD check. */

  dvFelMel = felHudResumeConfirmed = 0;
  assert(logDtsStage("{\"dtsStage\":{\"name\":\"fel-load\",\"detail\":\"SHVC/FEL\"}}"));
  viuVideo = 1;
  video_fel_hud(&hud);
  assert(hud.dv_checking && hud.fel_active);
  assert(logDtsStage("{\"dtsStage\":{\"name\":\"fel-state\",\"detail\":\"Starfish FrameReady\"}}"));
  video_fel_hud(&hud);
  assert(!hud.dv_checking && hud.fel_active);

  converterResumeRequested = felHudResumeConfirmed = felHudFrameReady = 0;
  video_fel_hud(&hud);
  assert(!hud.dv_checking && hud.fel_active); /* Fresh playback keeps the existing HUD. */
  memset(felHud, 0, sizeof felHud);
  memset(&felHudMedia, 0, sizeof felHudMedia);
  dtsSessao = NULL;
  dtsModoDv = dvMkvPerfil = viuVideo = 0;
  strcpy(vidHdr, "none");
}

int main(void) {
  ligado=1;bus=(LSHandle *)(uintptr_t)1;lsCall=fake_buffer_load;
  sessao=9;modoLoad=0;test_buffer_preset=3;
  pending(sessao);movie_ready=0;
  for(int i=0;i<100;i++)bufferLoadBombear();
  assert(!loads && bufferLoad.session==sessao); // No Load while still probing.
  movie_ready=1;bufferLoadBombear();bufferLoadBombear();
  assert(loads==1 && !bufferLoad.session && strstr(loaded,"127.0.0.1:1234"));
  assert(strstr(loaded,"\"userBufferCtrl\":false"));
  pending(sessao);movie_ready=-1;movie_active=1;bufferLoadBombear();
  assert(loads==2 && !movie_active && !bufferLoad.session);
  assert(strstr(loaded,"fixture.invalid") && strstr(loaded,"\"userBufferCtrl\":true"));
  pending(sessao-1);movie_ready=1;bufferLoadBombear();assert(loads==2);
  pending(sessao);movie_ready=0;video_parar();
  movie_ready=1;bufferLoadBombear();assert(loads==2 && !bufferLoad.session);
  // The delayed native fallback must retain the branch's complete signed URL.
  pending(sessao);memset(bufferLoad.source,'x',sizeof bufferLoad.source-1);
  memcpy(bufferLoad.source,"https://fixture.invalid/",24);
  bufferLoad.source[sizeof bufferLoad.source-1]=0;
  movie_ready=-1;bufferLoadBombear();
  assert(loads==3 && strstr(loaded,bufferLoad.source));
  assert(loaded[strlen(loaded)-1]=='}');
  // The fine opacity scale must reach the real LG call after the playback merge.
  snprintf(midia,sizeof midia,"subtitle-fixture");
  VideoLegendaEstilo e={.tamanho=120,.corBorda=-1};
  for(int id=0;id<LEG_OPAC_N;id++) {
    e.opacidade=id;video_legenda_estilo(&e);
    assert(native_opacity==leg_opacidade_byte(id) && opacity_calls==id+1);
  }
  dtsSessao=(DtsPlayback *)(uintptr_t)1;video_legenda_estilo(&e);
  assert(opacity_calls==LEG_OPAC_N); // Converter overlay owns its subtitle style.
  dtsSessao=NULL;midia[0]=0;temEstilo=0;ligado=0;

  dtsSessao=NULL;
  check_fel_probe();
  check_buffer_hud();
  check_resume_dolby_hud();
  posSeg=10;durSeg=100;bufferSeg=20;
  movie_snapshot=(DtsBufferInfo){.contiguous_bytes=200,.capacity_bytes=256,.total=1000};
  movie_active=1;
  assert(fabs(video_buffer_fim()-40)<.001);
  movie_snapshot.contiguous_bytes=950;
  assert(fabs(video_buffer_fim()-100)<.001);
  movie_snapshot.contiguous_bytes=0;
  assert(video_buffer_fim()==20);
  movie_snapshot.contiguous_bytes=200;movie_active=-1;
  assert(video_buffer_fim()==20);
  movie_active=1;dtsSessao=(DtsPlayback *)(uintptr_t)1;
  assert(video_buffer_fim()==20); // Inactive converter ignores the native proxy.
  pump_status=(DtsPlaybackStatus){.prepared=1,
    .buffer={.ready_bytes=12*1048576LL,.capacity_bytes=132*1048576LL,
             .total=100*1048576LL,.contiguous_bytes=6*1048576LL},.buffered_until=14};
  bufferSeg=0;
  assert(fabs(video_buffer_fim()-16)<.001); // Stop at a gap, not all 12 MiB ready.
  pump_status.buffered_until=25;
  assert(fabs(video_buffer_fim()-25)<.001); // Include frames already fed to LG.
  pump_status.buffer.contiguous_bytes=100*1048576LL;
  assert(video_buffer_fim()==100); // Never extend past the file duration.
  pump_status.buffer.split_mp4=1;
  assert(video_buffer_fim()==25); // Distant MP4 ranges use queued playback time.
  bufferSeg=80;
  pump_status.buffer.video_contiguous_bytes=30*1048576LL;
  assert(video_buffer_fim()==40); // Count downloaded video beyond the TV queue.
  pump_status.buffer.contiguous_bytes=1024;
  assert(video_buffer_fim()==40); // Switching to the audio range does not move the bar.
  pump_status.buffer.video_contiguous_bytes=0;
  pump_status.buffered_until=5;
  assert(video_buffer_fim()==10); // No cached progress ahead at the new position.
  pump_status.buffered_until=110;
  assert(video_buffer_fim()==100);
  bufferSeg=0;
  pump_status.failed=1;
  assert(video_buffer_fim()==0);
  pump_status=(DtsPlaybackStatus){0};dtsSessao=NULL;
  movie_active=1;sessao=41;ligado=0;midia[0]=0;acb=0;
  int stops=movie_stops;
  pararSessao();
  assert(movie_stops==stops+1 && !movie_active && movie_stop_session==42);
  const char *mp4_error="{\"errorCode\":100,\"errorText\":\"Playing error\"}";
  mp4TestEnabled=fonteMp4=1;
  fonteTocou=modoLoad=dtsTentou=mp4PlainPlayed=mp4PlainPending=mp4Plain=0;
  snprintf(urlAtual,sizeof urlAtual,"https://fixture.invalid/event.mp4");
  eventoPayload(mp4_error,sessao);
  eventoPayload(mp4_error,sessao);
  eventoPayload(mp4_error,sessao);
  assert(mp4PlainPending && mp4Plain && !reconErroPend);
  eventoPayload("{\"playing\":{}}",sessao);
  assert(mp4PlainPlayed && !mp4PlainPending && !mp4Plain);
  eventoPayload(mp4_error,sessao);
  assert(!mp4PlainPending && reconErroPend && !fonteTocou);
  mp4PlainPlayed=0;
  eventoPayload(mp4_error,sessao);
  assert(mp4PlainPending);
  dtsTentou=1;
  int loads_before_failure=loads;
  unsigned session_before_failure=sessao;
  dtsVoltarNativo("fixture converter failure");
  assert(falhou && !mp4Plain && !mp4PlainPending && sessao!=session_before_failure && loads==loads_before_failure);
  assert(!strcmp(erroTexto,"fixture converter failure"));
  puts("video_moviebuffer: HUD buffer and HDR, native/DTS rail, fallback and shutdown passed");
}
