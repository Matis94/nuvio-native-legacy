typedef struct {
  char url[NV_MEDIA_URL_MAX], headers[sizeof cabsHttp];
  unsigned session;
  volatile int cancelled;
  int finished, supported;
} Hdr10PlusJob;

static pthread_mutex_t hdr10plusProbeLock = PTHREAD_MUTEX_INITIALIZER;
static Hdr10PlusJob *hdr10plusJob;
static int hdr10plusEnabled, hdr10plusChecked, hdr10plusReady, hdr10plusActive;

static void *hdr10plusProbeWorker(void *opaque) {
  Hdr10PlusJob *job = opaque;
  const int supported = dts_engine_probe_hdr10plus(job->url, job->headers, &job->cancelled);
  pthread_mutex_lock(&hdr10plusProbeLock);
  if (hdr10plusJob == job) {
    job->finished = 1;
    job->supported = supported;
    job = NULL;
  }
  pthread_mutex_unlock(&hdr10plusProbeLock);
  free(job);
  return NULL;
}

static void hdr10plusDropProbe(void) {
  pthread_mutex_lock(&hdr10plusProbeLock);
  Hdr10PlusJob *job = hdr10plusJob;
  hdr10plusJob = NULL;
  if (job && !job->finished) {
    hdr10plusChecked = 0;
    __atomic_store_n(&job->cancelled, 1, __ATOMIC_RELAXED);
  } else free(job);
  pthread_mutex_unlock(&hdr10plusProbeLock);
}

static int hdr10plusProbeReady(void) {
  const int nativeHdr = !strcasecmp(vidHdr, "HDR10") || !strcasecmp(vidHdr, "HDR10+") ||
                        (vuiTrans == 16 && (vuiPrim == 9 || vuiMatriz == 9));
  /* Some webOS MP4 loads identify HEVC but leave the HDR and color fields
   * unspecified. Let the bitstream probe confirm HDR10+ in that case. */
  const int unknownHdrHevcMp4 = !strcasecmp(vidHdr, "none") &&
      (fonteMp4 || nv_url_e_mp4(urlAtual)) &&
      (strstr(vidCodec, "h265") || strstr(vidCodec, "hevc") ||
       !strcasecmp(vidCodec, "hev1") || !strcasecmp(vidCodec, "hvc1"));
  if (!hdr10plusEnabled || !ligado || !pronto || modoLoad || semDVForcado ||
      dtsTentou || dtsNativePending || falhou || terminou || tbq_ativo() ||
      extCheckActive || extAudioRequested() || dvMkvPerfil || video_tem_dolby_vision() ||
      (!nativeHdr && !unknownHdrHevcMp4)) {
    if (hdr10plusJob) hdr10plusDropProbe();
    return 0;
  }
  const unsigned session = __atomic_load_n(&sessao, __ATOMIC_ACQUIRE);
  if (!hdr10plusChecked) {
    hdr10plusChecked = 1;
    if ((strncmp(urlAtual, "http://", 7) && strncmp(urlAtual, "https://", 8)) ||
        !dts_playback_enabled() || !dtsLiberadoNestaTv()) return 0;
    Hdr10PlusJob *job = calloc(1, sizeof *job);
    if (!job) return 0;
    job->session = session;
    snprintf(job->url, sizeof job->url, "%s", urlAtual);
    snprintf(job->headers, sizeof job->headers, "%s", cabsHttp);
    pthread_t thread;
    pthread_mutex_lock(&hdr10plusProbeLock);
    hdr10plusJob = job;
    const int failed = pthread_create(&thread, NULL, hdr10plusProbeWorker, job) != 0;
    if (failed) hdr10plusJob = NULL;
    pthread_mutex_unlock(&hdr10plusProbeLock);
    if (failed) free(job);
    else {
      pthread_detach(thread);
      printf("[hdr10plus-dv81] probe started nativeHDR=%s codec=%s\n", vidHdr, vidCodec);
      fflush(stdout);
    }
  }
  if (hdr10plusJob) {
    pthread_mutex_lock(&hdr10plusProbeLock);
    const int finished = hdr10plusJob->finished;
    if (finished) hdr10plusReady = hdr10plusJob->session == session && hdr10plusJob->supported;
    pthread_mutex_unlock(&hdr10plusProbeLock);
    if (finished) hdr10plusDropProbe();
  }
  return hdr10plusReady;
}
