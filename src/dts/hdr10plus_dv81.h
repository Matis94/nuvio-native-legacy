#ifndef NUVIO_HDR10PLUS_DV81_H
#define NUVIO_HDR10PLUS_DV81_H

#include <libavformat/avformat.h>
#include <libavutil/hdr_dynamic_metadata.h>
#include <libavutil/mastering_display_metadata.h>

#include "dv7.h"
#include "hevc_sei.h"

typedef struct {
  uint32_t peak_tenth_nits, average_tenth_nits;
  uint16_t mastering_max_nits, mastering_min_ten_thousandths, max_cll, max_fall;
} NvHdr10PlusLevels;

extern ptrdiff_t nv_hdr10plus_dv81_rpu(const NvHdr10PlusLevels *, int refresh,
                                      uint8_t *, size_t);

typedef struct {
  NvHdr10PlusLevels levels;
  uint8_t rpu[1024];
  size_t rpu_size;
  int refresh, generated_refresh;
} NvHdr10PlusState;

typedef struct {
  int picture, native_dv, dynamic, hdr10plus_sei;
  size_t rpu_offset;
} NvHdr10PlusAccessUnit;

static inline unsigned nv_hdr10plus_scaled(AVRational value, unsigned scale) {
  if (value.num <= 0 || value.den <= 0) return 0;
  const uint64_t scaled = ((uint64_t)value.num * scale + (unsigned)value.den / 2) /
                          (unsigned)value.den;
  return scaled > 100000 ? 100000 : (unsigned)scaled;
}

static inline uint16_t nv_hdr10plus_static_value(unsigned value) {
  return value > 10000 ? 10000 : (uint16_t)value;
}

static inline void nv_hdr10plus_stream_levels(const AVCodecParameters *par,
                                               NvHdr10PlusLevels *levels) {
  const AVPacketSideData *side = av_packet_side_data_get(par->coded_side_data,
      par->nb_coded_side_data, AV_PKT_DATA_MASTERING_DISPLAY_METADATA);
  if (side && side->size >= sizeof(AVMasteringDisplayMetadata)) {
    const AVMasteringDisplayMetadata *display = (const void *)side->data;
    if (display->has_luminance) {
      levels->mastering_max_nits = nv_hdr10plus_static_value(nv_hdr10plus_scaled(display->max_luminance, 1));
      levels->mastering_min_ten_thousandths =
          nv_hdr10plus_static_value(nv_hdr10plus_scaled(display->min_luminance, 10000));
    }
  }
  side = av_packet_side_data_get(par->coded_side_data, par->nb_coded_side_data,
                                 AV_PKT_DATA_CONTENT_LIGHT_LEVEL);
  if (side && side->size >= sizeof(AVContentLightMetadata)) {
    const AVContentLightMetadata *light = (const void *)side->data;
    levels->max_cll = nv_hdr10plus_static_value(light->MaxCLL);
    levels->max_fall = nv_hdr10plus_static_value(light->MaxFALL);
  }
}

static inline int nv_hdr10plus_track(const AVFormatContext *fmt) {
  if (!fmt->iformat || (!strstr(fmt->iformat->name, "matroska") &&
                         !strstr(fmt->iformat->name, "mov"))) return -1;
  int video = -1;
  for (unsigned i = 0; i < fmt->nb_streams; ++i) {
    const AVStream *stream = fmt->streams[i];
    const AVCodecParameters *par = stream->codecpar;
    if (par->codec_type != AVMEDIA_TYPE_VIDEO || (stream->disposition & AV_DISPOSITION_ATTACHED_PIC))
      continue;
    if (video >= 0 || par->codec_id != AV_CODEC_ID_HEVC ||
        par->codec_tag == MKTAG('e','n','c','v') ||
        av_packet_side_data_get(par->coded_side_data, par->nb_coded_side_data, AV_PKT_DATA_DOVI_CONF) ||
        av_packet_side_data_get(par->coded_side_data, par->nb_coded_side_data, AV_PKT_DATA_ENCRYPTION_INIT_INFO))
      return -1;
    video = (int)i;
  }
  if (video < 0) return -1;
  const AVCodecParameters *par = fmt->streams[video]->codecpar;
  /* Some demuxers leave profile and pixel format unknown during a short probe.
   * In that case use the HEVC configuration record, which carries Main 10 and
   * the luma/chroma bit depths without decoding a picture. */
  const uint8_t *hvcc = par->extradata;
  const int hvcc_main10 = hvcc && par->extradata_size >= 23 && hvcc[0] == 1 &&
      (hvcc[1] & 31) == AV_PROFILE_HEVC_MAIN_10 && (hvcc[16] & 3) == 1 &&
      (hvcc[17] & 7) == 2 && (hvcc[18] & 7) == 2;
  const int main10 = par->format == AV_PIX_FMT_YUV420P10LE ||
      (par->format == AV_PIX_FMT_NONE && (par->profile == AV_PROFILE_HEVC_MAIN_10 || hvcc_main10));
  if (par->color_trc != AVCOL_TRC_SMPTE2084 || par->color_primaries != AVCOL_PRI_BT2020 ||
      par->color_space != AVCOL_SPC_BT2020_NCL || !main10)
    return -1;
  return video;
}

static inline int nv_hdr10plus_dynamic_levels(const AVDynamicHDRPlus *raw,
                                               NvHdr10PlusLevels *levels) {
  if (!raw->num_windows || raw->application_version > 1) return 0;
  const AVHDRPlusColorTransformParams *window = &raw->params[0];
  unsigned average = nv_hdr10plus_scaled(window->average_maxrgb, 100000);
  unsigned peak = 0;
  for (unsigned i = 0; i < window->num_distribution_maxrgb_percentiles && i < 15; ++i) {
    const AVHDRPlusPercentile *sample = &window->distribution_maxrgb[i];
    if (raw->application_version == 1 && (sample->percentage == 5 || sample->percentage == 10))
      continue;
    const unsigned value = nv_hdr10plus_scaled(sample->percentile, 100000);
    if (value > peak) peak = value;
  }
  if (!peak) {
    for (unsigned i = 0; i < 3; ++i) {
      const unsigned value = nv_hdr10plus_scaled(window->maxscl[i], 100000);
      if (value > peak) peak = value;
    }
  }
  if (!peak || average > peak) return 0;
  levels->peak_tenth_nits = peak;
  levels->average_tenth_nits = average;
  return 1;
}

static inline void nv_hdr10plus_read_sei(const uint8_t *nal, size_t size,
                                          NvHdr10PlusLevels *levels, NvHdr10PlusAccessUnit *unit) {
  static const uint8_t registration[] = {0xb5, 0, 0x3c, 0, 1, 4};
  NvHevcSeiReader reader = {nal, size, 2, 0};
  uint8_t payload[AV_HDR_PLUS_MAX_PAYLOAD_SIZE + sizeof registration];
  if (size > NV_HEVC_SEI_NAL_MAX) return;
  for (unsigned msg = 0; msg < NV_HEVC_SEI_MESSAGES_MAX && !nv_hevc_sei_trailer(&reader); ++msg) {
    size_t type, bytes, ignored;
    if (!nv_hevc_sei_number(&reader, &type, &ignored) ||
        !nv_hevc_sei_number(&reader, &bytes, &ignored) || bytes > size) return;
    const int capture = ((type == 4 && bytes > sizeof registration) ||
                         (type == 137 && bytes == 24) || (type == 144 && bytes == 4)) &&
                        bytes <= sizeof payload;
    for (size_t i = 0; i < bytes; ++i) {
      uint8_t value;
      if (!nv_hevc_sei_byte(&reader, &value)) return;
      if (capture) payload[i] = value;
    }
    if (!capture) continue;
    if (type == 4 && !memcmp(payload, registration, sizeof registration) &&
        payload[sizeof registration] <= 1) {
      unit->hdr10plus_sei = 1;
      AVDynamicHDRPlus raw = {0};
      if (av_dynamic_hdr_plus_from_t35(&raw, payload + sizeof registration,
                                       bytes - sizeof registration) >= 0)
        unit->dynamic |= nv_hdr10plus_dynamic_levels(&raw, levels);
    } else if (type == 137) {
      const uint32_t peak = ((uint32_t)payload[16] << 24) | ((uint32_t)payload[17] << 16) |
                           ((uint32_t)payload[18] << 8) | payload[19];
      const uint32_t black = ((uint32_t)payload[20] << 24) | ((uint32_t)payload[21] << 16) |
                            ((uint32_t)payload[22] << 8) | payload[23];
      if (peak >= 10000 && peak <= 100000000 && black <= 10000 && black < peak) {
        levels->mastering_max_nits = (uint16_t)((peak + 5000) / 10000);
        levels->mastering_min_ten_thousandths = (uint16_t)black;
      }
    } else if (type == 144) {
      const unsigned cll = ((unsigned)payload[0] << 8) | payload[1];
      const unsigned fall = ((unsigned)payload[2] << 8) | payload[3];
      if (cll && cll <= 10000) levels->max_cll = (uint16_t)cll;
      if (fall && fall <= 10000) levels->max_fall = (uint16_t)fall;
    }
  }
}

static inline int nv_hdr10plus_scan(const uint8_t *data, size_t size, int length_size,
                                     NvHdr10PlusLevels *levels, NvHdr10PlusAccessUnit *unit) {
  if (!data || size < 3 || size > NV_HEVC_SEI_PACKET_MAX) return 0;
  *unit = (NvHdr10PlusAccessUnit){.rpu_offset = size};
  size_t prefix = 0;
  size_t at = length_size ? 0 : nv_dv7_start(data, size, 0, &prefix);
  if (!length_size && at == size) return 0;
  while (at < size) {
    size_t begin, end, next_prefix = 0;
    if (length_size) {
      if (size - at < (size_t)length_size) return 0;
      begin = at + (size_t)length_size;
      size_t count = 0;
      for (size_t i = at; i < begin; ++i) count = (count << 8) | data[i];
      if (count > size - begin) return 0;
      end = begin + count;
    } else {
      begin = at + prefix;
      end = nv_dv7_start(data, size, begin, &next_prefix);
    }
    if (end - begin < 2 || (data[begin] & 0x80) || !(data[begin + 1] & 7)) return 0;
    const unsigned type = (data[begin] >> 1) & 63;
    const unsigned layer = ((data[begin] & 1) << 5) | (data[begin + 1] >> 3);
    if (type == 62 || type == 63 || layer) unit->native_dv = 1;
    if (type < 32) unit->picture = 1;
    if ((type == 36 || type == 37) && unit->rpu_offset == size) unit->rpu_offset = at;
    if (type == 39 || type == 40)
      nv_hdr10plus_read_sei(data + begin, end - begin, levels, unit);
    at = end;
    prefix = next_prefix;
  }
  return 1;
}

/* Probe only as far as the first decodable HDR10+ picture. The stream opener
 * repeats this check before advertising DV, including when resuming mid-file. */
static inline int nv_hdr10plus_prime(AVFormatContext *fmt, int video, NvHdr10PlusState *state) {
  AVPacket *packet = av_packet_alloc();
  if (!packet) return 0;
  const AVCodecParameters *par = fmt->streams[video]->codecpar;
  const int length = par->extradata_size >= 23 && par->extradata[0] == 1
                   ? (par->extradata[21] & 3) + 1 : 0;
  nv_hdr10plus_stream_levels(par, &state->levels);
  unsigned bytes = 0;
  int found = 0;
  for (int i = 0; i < 96 && bytes < 8u * 1024 * 1024 && av_read_frame(fmt, packet) >= 0; ++i) {
    if (packet->size > 0) bytes += (unsigned)packet->size;
    if (packet->stream_index == video) {
      if (av_packet_get_side_data(packet, AV_PKT_DATA_ENCRYPTION_INFO, NULL)) break;
      NvHdr10PlusAccessUnit unit;
      if (packet->size <= 0 || !nv_hdr10plus_scan(packet->data, (size_t)packet->size,
                                                  length, &state->levels, &unit) || unit.native_dv)
        break;
      if (unit.dynamic && unit.picture) {
        const ptrdiff_t count = nv_hdr10plus_dv81_rpu(&state->levels, 1, state->rpu, sizeof state->rpu);
        if (count > 0) {
          state->rpu_size = (size_t)count;
          state->refresh = state->generated_refresh = 1;
          found = 1;
        }
        break;
      }
    }
    av_packet_unref(packet);
  }
  av_packet_free(&packet);
  return found;
}

#endif
