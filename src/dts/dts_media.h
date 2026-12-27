/* C-only boundary shared by the FFmpeg worker and generation-specific LG ABI.
 * Time is absolute content time, in signed nanoseconds; no URL crosses it. */
#ifndef NV_DTS_MEDIA_H
#define NV_DTS_MEDIA_H
#include <stddef.h>
#include <stdint.h>
/* A remux can carry 100+ subtitle tracks (Fight Club: 138). The last slots stay
 * for audio, so subtitles never push the other version's tracks out of the
 * audio menu. ~124 bytes a track. */
#define DTS_TRACK_MAX 192
#define DTS_TRACK_AUDIO_RESERVE 16
enum { DTS_VIDEO = 1, DTS_AUDIO = 2, DTS_SUBTITLE = 3 };
enum { NV_FEL_P7_DUAL, NV_FEL_P81_SINGLE, NV_FEL_SHVC, NV_FEL_SHVC_LEGACY, NV_FEL_SHVC_WHOLE_AU, NV_FEL_SHVC_PARSER_RELAY };
enum { DTS_SHVC_OFF, DTS_SHVC_AUTO, DTS_SHVC_LEGACY, DTS_SHVC_WHOLE_AU, DTS_SHVC_PARSER_RELAY };
enum { DTS_FRAME_SHVC_REFERENCE = 1, DTS_FRAME_SHVC_KEY = 2 };
typedef struct {
  int stream_index, stream_id, kind, channels, forced;
  char codec[24], language[16], title[64];
} DtsTrack;
typedef struct {
  char video_codec[16], audio_codec[16], hdr[24];
  int width, height, fps_num, fps_den, channels, sample_rate;
  int color_primaries, color_transfer, color_matrix, dovi_profile;
  int dovi_level, dovi_rpu_present, dovi_el_present, dovi_bl_present;
  int dovi_bl_compatibility_id;
  int64_t duration_ns, start_ns;
  int audio_stream, video_stream;
  DtsTrack tracks[DTS_TRACK_MAX];
  int n_tracks;
  int dovi_shvc; /* DTS_SHVC_*: P8.1 RPU with two-layer SHVC when enabled. */
  int dovi_fel_single_control; /* Explicit 8.1/single playback from the FEL test menu. */
  uint64_t dovi_fel_source; /* In-memory source identity for paired diagnostics. */
} DtsMediaInfo;
typedef struct {
  int kind, stream_index;
  const unsigned char *data;
  size_t size;
  int64_t pts_ns, dts_ns, duration_ns;
  unsigned flags; /* SHVC video: display role and converter key status. */
} DtsFrame;
#endif
