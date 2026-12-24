#define _POSIX_C_SOURCE 200809L
#include "dts/dts_pipeline.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  int profile, loads, feeds, frames;
} FelEvents;

static void event(void *user, const char *json) {
  FelEvents *events = user;
  if (strstr(json, "\"name\":\"fel-load\"")) {
    assert(strstr(json, events->profile == 7 ? "P7/dual" : "P8.1/single"));
    ++events->loads;
  }
  if (strstr(json, "\"name\":\"fel-feed\"")) {
    assert(strstr(json, "Feed OK: 1"));
    assert(strstr(json, events->profile == 7 ?
      "VCL0=1 EL63=1 RPU62=1 VCL>0=0" : "VCL0=1 EL63=0 RPU62=1 VCL>0=1"));
    ++events->feeds;
  }
  if (strstr(json, "Starfish FrameReady")) ++events->frames;
}

int main(int argc, char **argv) {
  assert(argc == 3);
  assert(!setenv("NUVIO_DTS_ADAPTER_DIR", argv[1], 1));
  FelEvents events = {.profile = atoi(argv[2])};
  assert(events.profile == 7 || events.profile == 8);
  DtsPipeline *pipeline = dts_pipeline_create("app", "\"window", 0, event, &events);
  assert(pipeline);
  DtsMediaInfo info = {
    .video_codec = "hevc", .audio_codec = "aac", .hdr = "DolbyVision",
    .width = 1920, .height = 1080, .channels = 2, .sample_rate = 48000,
    .dovi_level = 6, .dovi_rpu_present = 1, .dovi_bl_present = 1,
    .dovi_profile = events.profile,
    .dovi_el_present = events.profile == 7,
    .dovi_bl_compatibility_id = events.profile == 7 ? 6 : 1,
  };
  if (events.profile == 7) {
    info.dovi_el_present = 0;
    assert(!dts_pipeline_load(pipeline, &info, 2.5));
    info.dovi_el_present = 1;
  }
  assert(dts_pipeline_load(pipeline, &info, 2.5));
  assert(events.loads == 1);

  const unsigned char p7[] = {0,0,1,2,1,0xaa,0,0,1,126,1,0xbb,0,0,1,124,1,0xcc,
                              0,0,1,78,1,0x04,0x07,0xb5,0,0x3c,0,1,4,0xaa,0x80};
  const unsigned char shvc[] = {0,0,1,2,1,0xaa,0,0,1,2,9,0xbb,0,0,1,124,1,0xcc};
  DtsFrame frame = {
    .kind = DTS_VIDEO, .pts_ns = 3000000000LL,
    .data = events.profile == 7 ? p7 : shvc,
    .size = events.profile == 7 ? sizeof p7 : sizeof shvc,
  };
  assert(dts_pipeline_feed(pipeline, &frame) == 0);
  assert(!events.feeds && !events.frames);
  assert(dts_pipeline_feed(pipeline, &frame) == 1);
  assert(events.feeds == 1 && events.frames == 1);
  dts_pipeline_destroy(pipeline);
  printf("Starfish FEL transport diagnostics OK (profile %d)\n", events.profile);
  return 0;
}
