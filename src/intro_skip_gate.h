// When the automatic intro skip may fire.
//
// `tocando` arrives when the host accepted Start, not when the demuxer can seek. Measured (log 23/11): "[player] tocando em 1646 ms", the auto skip 3 ms later, "Failed to set play position : InvalidState", the player died, and the reconnect repeated the same seek three times. Two sources ended in "escolha manual nao abriu em 25001 ms: erro de fonte" and the sheet blamed them ("8 ja recusada(s) pelo automatico") when the defect was the seek.
//
// No minimum position here (#21 fix-up): an intro can start at zero. A recently refused seek holds the next attempt. Tizen 4/5 and webOS also wait for an outstanding seek. On webOS an early skip could replace the saved-position seek before the player even sent it.
//
// The hold is short on purpose, not a number picked by feel. The intros on this show are 49-54 s (one was 264 s) and the skip exists to land in the first seconds of that, so a 30 s hold ate the whole intro and turned the skip into "never skips". Two seconds cover the case in the log, where the seek is refused, the player reopens, and the position moves again about 2 s later. The hold is not what prevents the three repeats either: not resending a seek on top of a refusal is, and 2 s already separates attempts.
#define INTRO_SKIP_HOLD_MS    2000u
#define INTRO_SKIP_MAX_ATTEMPTS  2

// The refusal hold and the one retry apply to every Tizen and webOS build.
// seekInFlight: unconfirmed seek; refusalAgeMs: -1 = never.
static inline int nv_intro_skip_ready(int seekInFlight, long refusalAgeMs) {
  if (refusalAgeMs >= 0 && (unsigned long)refusalAgeMs < INTRO_SKIP_HOLD_MS) return 0;
#if defined(NV_TPK40) || defined(NV_WEBOS)
  if (seekInFlight) return 0;
#else
  (void)seekInFlight;
#endif
  return 1;
}
static inline int nv_intro_skip_can_retry(int attempts) {
  return attempts < INTRO_SKIP_MAX_ATTEMPTS;
}
