/* Exercise the real demux, Range IO, seek, and SHVC converter without an LG TV. */
#define main mkv_p8_baseline_main
#include "dv7_engine.c"
#undef main

FILE *__real_fopen(const char *path,const char *mode);

FILE *__wrap_fopen(const char *path,const char *mode) {
  if (strcmp(path,"/lib/firmware/vdec.bin")) return __real_fopen(path,mode);
  FILE *firmware=tmpfile();
  assert(firmware);
  fputs(getenv("NV_TEST_VX_CODEC")?"vx_codec":"legacy",firmware);
  rewind(firmware);
  return firmware;
}

static int drain_fel(DtsEngine *e,int expect_audio,int64_t target) {
  const DtsMediaInfo *info=dts_engine_info(e);
  assert(info->dovi_shvc && info->width==3840 && info->height==2160);
  assert((info->audio_stream>=0)==expect_audio);
  DtsFrame f;
  int result,video=0,audio=0;
  while ((result=dts_engine_next(e,&f))>0) {
    if (f.kind==DTS_AUDIO) { audio++; continue; }
    if (f.kind!=DTS_VIDEO || f.flags&DTS_FRAME_SHVC_REFERENCE) continue;
    size_t prefix,at=nv_dv7_start(f.data,f.size,0,&prefix);
    unsigned layers=0;
    int rpu=0;
    while (at<(size_t)f.size) {
      size_t begin=at+prefix,next_prefix,end=nv_dv7_start(f.data,f.size,begin,&next_prefix);
      assert(end-begin>=2);
      const unsigned type=(f.data[begin]>>1)&63;
      const unsigned layer=((f.data[begin]&1)<<5)|(f.data[begin+1]>>3);
      if (type<32 && layer<2) layers|=1u<<layer;
      if (type==62) rpu++;
      at=end;
      prefix=next_prefix;
    }
    assert(layers==3 && rpu==1);
    video+=f.pts_ns>=target;
  }
  check(e,result);
  assert(video>0 && (audio>0)==expect_audio);
  return video;
}

static void exercise(DtsEngine *e,const char *path,int audio) {
  fprintf(stderr,"FEL start, forward seek, rewind and resume: %s\n",path);
  check(e,dts_engine_open(e,path,"",-1,0,0));
  assert(drain_fel(e,audio,0)==20);
  check(e,dts_engine_seek(e,.4));
  drain_fel(e,audio,400000000);
  check(e,dts_engine_seek(e,0));
  assert(drain_fel(e,audio,0)==20);
  check(e,dts_engine_open(e,path,"",-1,0,.4));
  drain_fel(e,audio,400000000);
}

int main(int argc,char **argv) {
  assert(argc==8 || argc==9);
  volatile int cancel=0;
  assert(dts_engine_probe_mp4_fel(argv[1],"",&cancel));
  assert(dts_engine_probe_mp4_fel(argv[2],"",&cancel));
  assert(dts_engine_probe_mp4_fel(argv[3],"",&cancel));
  assert(!dts_engine_probe_mp4_fel(argv[4],"",&cancel));
  assert(!dts_engine_probe_mp4_fel(argv[5],"",&cancel));
  assert(!dts_engine_probe_mp4_fel(argv[6],"",&cancel));
  if (argc==9) assert(!dts_engine_probe_mp4_fel(argv[8],"",&cancel));
  cancel=1;
  assert(!dts_engine_probe_mp4_fel(argv[1],"",&cancel));

  DtsEngine *e=dts_engine_create();
  assert(e);
  dts_engine_dv(e,1);
  dts_engine_enable_fel(e,1);
  exercise(e,argv[1],1);
  exercise(e,argv[2],1);
  exercise(e,argv[3],0);
  exercise(e,argv[6],1); /* Reuse the same engine for legacy MKV. */

  check(e,dts_engine_open(e,argv[7],"",-1,0,0));
  DtsFrame f;
  int result;
  while ((result=dts_engine_next(e,&f))>0) assert(f.kind!=DTS_VIDEO);
  assert(result<0);

  dts_engine_enable_fel(e,0);
  assert(dts_engine_open(e,argv[1],"",-1,0,0)<0);
  check(e,dts_engine_open(e,argv[5],"",-1,0,0));
  check_dv(e);
  assert(!dts_engine_info(e)->dovi_shvc);
  dts_engine_destroy(e);
  puts("PASS FEL MP4 and MKV: paired layers and RPU after open, forward seek, rewind and resume");
  return 0;
}
