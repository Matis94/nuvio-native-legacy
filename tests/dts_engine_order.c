/* Download order of the MP4 retry: a range the reader waits for must not sit
 * behind the whole read-ahead queue (video and audio far apart in one file). */
#include "../src/dts/dts_engine.c"
#include <assert.h>
#include <unistd.h>
static unsigned requests;
static int64_t fixture_total=INT64_C(1)<<31;
char *rede_range_headers(const char *raw,int public_only) {
  (void)public_only;return strdup(raw?raw:"");
}
int rede_fluxo64(const char *url,const char *headers,int64_t start,
                 int (*sink)(void *,const char *,size_t),void *opaque,
                 int64_t *total,int *status,volatile int *cancel,
                 char *final,int *cross,long stall_ms,int64_t *bytes) {
  (void)url;(void)headers;(void)start;(void)sink;(void)opaque;
  (void)total;(void)status;(void)cancel;(void)final;(void)cross;
  (void)stall_ms;(void)bytes;
  assert(!"ranges only");
  return -1;
}
/* Every request takes 20 ms, so the queue is still pending when we jump. */
char *rede_baixar_trecho64_relato(const char *u,const char *h,int64_t s,int64_t e,long *n,
 int64_t *t,int *status,volatile int *c,char *f,int *x,volatile int *urgent,unsigned idle,int *stalled,int *retry_after) {
  (void)u;(void)h;(void)c;(void)urgent;(void)idle;
  if(f)f[0]=0;
  if(x)*x=0;
  if(stalled)*stalled=0;
  if(retry_after)*retry_after=-1;
  __atomic_add_fetch(&requests,1,__ATOMIC_RELAXED);
  usleep(20000);
  *t=fixture_total;
  if(s>=*t) {*n=0;*status=416;return NULL;}
  if(e>=*t)e=*t-1;
  *n=(long)(e-s+1); *status=206;
  char *data=malloc(*n); assert(data);
  for(long i=0;i<*n;i++)data[i]=(char)((s+i)%251);
  return data;
}
char *rede_baixar_trecho64_final(const char *u,const char *h,int64_t s,int64_t e,long *n,
 int64_t *t,int *status,volatile int *c,char *f,int *x) {
  return rede_baixar_trecho64_relato(u,h,s,e,n,t,status,c,f,x,NULL,0,NULL,NULL);
}
static unsigned jump(int mib,int plain) {
  DtsEngine *e=dts_engine_create(); assert(e);
  e->url=strdup("http://fixture/file.mp4"); e->headers=strdup("");
  e->plain_mp4=plain;
  e->range_bytes=64*1024;                      /* same queue shape, less RAM */
  e->range_slots=mib/4-2;
  uint8_t byte;
  assert(read_range(e,&byte,1)==1);
  unsigned before=__atomic_load_n(&requests,__ATOMIC_RELAXED);
  int64_t far=(int64_t)(e->range_slots-1)*e->range_bytes;   /* still queued */
  assert(seek_range(e,far,SEEK_SET)==far);
  assert(read_range(e,&byte,1)==1);
  unsigned waited=__atomic_load_n(&requests,__ATOMIC_RELAXED)-before;
  dts_engine_destroy(e);
  return waited;
}
/* Exercise repeated side-block renewals, not just the initial split hit.
 * Same slot counts as Auto/64/128/256; scaled payloads keep the fixture fast.
 * The main cache and every ready main interval must survive each refill. */
static void split_refills(int mib) {
  DtsEngine *e=dts_engine_create(); assert(e);
  e->url=strdup("http://fixture/split.mp4");e->headers=strdup("");
  e->plain_mp4=1;e->mp4_side_reserved=2;
  int blocks=mib?mib/4:RANGE_SLOTS;
  e->range_slots=blocks-3;e->range_bytes=64*1024;
  int64_t audio=INT64_C(1370615899),video=INT64_C(403945);
  uint8_t byte;
  assert(seek_range(e,audio,SEEK_SET)==audio);
  assert(read_range(e,&byte,1)==1 && byte==audio%251);
  assert(seek_range(e,video,SEEK_SET)==video);
  assert(read_range(e,&byte,1)==1 && byte==video%251);
  e->mp4_video_pos=video+1;
  pthread_mutex_lock(&e->range_lock);
  for(int i=0;i<e->range_slots;i++)
    while(e->ranges[i].state!=3)pthread_cond_wait(&e->range_wake,&e->range_lock);
  int64_t main_next=e->range_next;
  char *main=e->cache;
  char *ready[RANGE_SLOTS_MAX];
  for(int i=0;i<e->range_slots;i++)ready[i]=e->ranges[i].data;
  pthread_mutex_unlock(&e->range_lock);
  DtsBufferInfo b;
  for(int cycle=0;cycle<3;cycle++) {
    int64_t last=audio+(cycle+1)*e->range_bytes-1;
    if(cycle!=1) {
      assert(seek_range(e,last,SEEK_SET)==last);
      assert(read_range(e,&byte,1)==1 && byte==last%251);
      pthread_mutex_lock(&e->range_lock);
      DtsRangeJob *side=&e->ranges[e->range_slots];
      assert(side->state && side->start==last+1);
      /* First use a completed prefetch, then demand an unqueued block,
       * finally consume a refill which may still be running. */
      if(cycle==0)while(side->state!=3)pthread_cond_wait(&e->range_wake,&e->range_lock);
      pthread_mutex_unlock(&e->range_lock);
    } else assert(seek_range(e,last+1,SEEK_SET)==last+1);
    dts_engine_buffer_info(e,&b);
    assert(b.split_mp4 && b.split_mp4_cached_bytes<=b.capacity_bytes);
    assert(b.capacity_bytes==blocks*e->range_bytes);
    int64_t ahead=b.video_contiguous_bytes;
    assert(read_range(e,&byte,1)==1 && byte==(last+1)%251);
    assert(e->mp4_side_start==last+1 && e->cache==main);
    assert(seek_range(e,video+1,SEEK_SET)==video+1);
    assert(read_range(e,&byte,1)==1 && byte==(video+1)%251);
    pthread_mutex_lock(&e->range_lock);
    assert(e->range_next==main_next && e->range_threads==1);
    for(int i=0;i<e->range_slots;i++)assert(e->ranges[i].state==3 && e->ranges[i].data==ready[i]);
    pthread_mutex_unlock(&e->range_lock);
    dts_engine_buffer_info(e,&b);
    assert(b.video_contiguous_bytes==ahead && b.split_mp4_cached_bytes<=b.capacity_bytes);
  }
  /* A distant real seek still clears/repositions the main queue. */
  int64_t target=INT64_C(700000000);
  assert(seek_range(e,target,SEEK_SET)==target);
  assert(read_range(e,&byte,1)==1 && byte==target%251);
  assert(e->cache_start==target);
  dts_engine_destroy(e);
  fprintf(stderr,"PASS: split MP4 %d MiB, three side renewals, unchanged main cache, one HTTP lane, distant seek.\n",mib);
}
/* Reproduce the 2.0.9.3 seek log: video occupies the first ~1.3 GB,
 * audio the final ~90 MB. After seeking, its new byte offset is outside
 * the old side block. It must never rebase the main queue to near EOF. */
static void indexed_split_seeks(int mib,int full_blocks) {
  fixture_total=INT64_C(1464399579);
  DtsEngine *e=dts_engine_create();assert(e);
  e->url=strdup("http://fixture/indexed-split.mp4");e->headers=strdup("");
  e->plain_mp4=1;e->mp4_side_reserved=2;
  const int blocks=mib?mib/4:RANGE_SLOTS;
  e->range_slots=blocks-3;e->range_bytes=full_blocks?RANGE_BYTES_DV:64*1024;
  e->fmt=avformat_alloc_context();assert(e->fmt);
  AVStream *video=avformat_new_stream(e->fmt,NULL),*audio=avformat_new_stream(e->fmt,NULL);
  assert(video && audio);
  assert(av_add_index_entry(video,48,0,1208,0,AVINDEX_KEYFRAME)>=0);
  assert(av_add_index_entry(video,1370610000,1,1000,0,AVINDEX_KEYFRAME)>=0);
  assert(av_add_index_entry(audio,1370615899,0,23,0,AVINDEX_KEYFRAME)>=0);
  assert(av_add_index_entry(audio,1462141600,1,93,0,AVINDEX_KEYFRAME)>=0);
  e->info.video_stream=video->index;e->info.audio_stream=audio->index;
  plain_mp4_index_split(e);
  assert(e->mp4_split_active && e->mp4_audio_lo==1370615899 && e->mp4_audio_hi==1462141693);
  const int64_t positions[][2]={
    {403945,1370615899},{1091687125,1444038002},
    {230040693,1385210050},{759929542,1417251336},{972929037,1433637635}
  };
  uint8_t byte;
  for(unsigned cycle=0;cycle<sizeof positions/sizeof *positions;cycle++) {
    int64_t v=positions[cycle][0],a=positions[cycle][1];
    if(cycle%2==0) {
      /* Audio arrives first (initial open or backwards seek). */
      int64_t cursor=e->range_next;
      char *old_main=e->cache;
      assert(seek_range(e,a,SEEK_SET)==a);
      assert(read_range(e,&byte,1)==1 && byte==a%251);
      assert(e->mp4_side_start==a && e->cache==old_main);
      if(cycle)assert(e->range_next==cursor);
    }
    assert(seek_range(e,v,SEEK_SET)==v);
    assert(read_range(e,&byte,1)==1 && byte==v%251);
    assert(e->cache_start<=v && v-e->cache_start<e->cache_size);
    e->mp4_video_pos=v+1;
    plain_mp4_recycle_before_video(e,e->mp4_video_pos);
    pthread_mutex_lock(&e->range_lock);
    for(int i=0;i<e->range_slots;i++)
      while(e->ranges[i].state!=3)pthread_cond_wait(&e->range_wake,&e->range_lock);
    int64_t cursor=e->range_next;
    char *main=e->cache;
    char *ready[RANGE_SLOTS_MAX];
    for(int i=0;i<e->range_slots;i++)ready[i]=e->ranges[i].data;
    pthread_mutex_unlock(&e->range_lock);
    assert(seek_range(e,a,SEEK_SET)==a);
    assert(read_range(e,&byte,1)==1 && byte==a%251);
    assert(e->mp4_side_start==a && e->cache==main);
    pthread_mutex_lock(&e->range_lock);
    assert(e->range_next==cursor && e->range_threads==1);
    for(int i=0;i<e->range_slots;i++)assert(e->ranges[i].state==3 && e->ranges[i].data==ready[i]);
    pthread_mutex_unlock(&e->range_lock);
    DtsBufferInfo b;dts_engine_buffer_info(e,&b);
    assert(b.split_mp4 && b.capacity_bytes==blocks*e->range_bytes);
    assert(b.video_contiguous_bytes==(blocks-2LL)*e->range_bytes-(v-e->cache_start)-1);
    assert(b.split_mp4_cached_bytes<=b.capacity_bytes);
    if(cycle==1) {
      /* Leave a speculative side request queued or running, then jump
       * backwards to unrelated audio on the following cycle. */
      int64_t last=a+e->range_bytes-1;
      assert(seek_range(e,last,SEEK_SET)==last);
      assert(read_range(e,&byte,1)==1 && byte==last%251);
      pthread_mutex_lock(&e->range_lock);
      assert(e->ranges[e->range_slots].state && e->ranges[e->range_slots].start==last+1);
      pthread_mutex_unlock(&e->range_lock);
    }
  }
  /* Seek forward into a completed main range. Blocks behind the playhead
   * must be recycled so they cannot permanently shrink forward read-ahead. */
  int64_t cached=e->cache_start+3*e->range_bytes+3;
  int64_t previous_next=e->range_next;
  char *side=e->mp4_side_cache;
  assert(seek_range(e,cached,SEEK_SET)==cached);
  assert(read_range(e,&byte,1)==1 && byte==cached%251);
  e->mp4_video_pos=cached+1;
  plain_mp4_recycle_before_video(e,e->mp4_video_pos);
  pthread_mutex_lock(&e->range_lock);
  for(int i=0;i<e->range_slots;i++) {
    while(e->ranges[i].state!=3)pthread_cond_wait(&e->range_wake,&e->range_lock);
    assert(e->ranges[i].start>cached);
  }
  assert(e->range_next==previous_next+3*e->range_bytes && e->mp4_side_cache==side);
  pthread_mutex_unlock(&e->range_lock);
  DtsBufferInfo b;dts_engine_buffer_info(e,&b);
  assert(b.video_contiguous_bytes==(blocks-2LL)*e->range_bytes-4);
  assert(b.split_mp4_cached_bytes<=b.capacity_bytes);
  avformat_free_context(e->fmt);e->fmt=NULL;
  dts_engine_destroy(e);
  fixture_total=INT64_C(1)<<31;
  fprintf(stderr,"PASS: indexed MP4 %d MiB (%s blocks), repeated distant forward/backward seeks in either packet order, full video queue, unchanged budget.\n",mib,full_blocks?"full-size":"scaled");
}
int main(void) {
  dts_engine_set_http_workers(1);
  static const int sizes[]={64,128,256};
  split_refills(0);
  for(int i=0;i<3;i++)split_refills(sizes[i]);
  indexed_split_seeks(0,0);
  for(int i=0;i<3;i++)indexed_split_seeks(sizes[i],0);
  if(getenv("NV_TEST_MP4_FULL_BLOCKS"))indexed_split_seeks(256,1);
  for(int i=0;i<3;i++) {
    unsigned retry=jump(sizes[i],1), other=jump(sizes[i],0);
    fprintf(stderr,"Buffer %d MiB: MP4 retry waited %u requests, other conversions %u.\n",
            sizes[i],retry,other);
    assert(retry<=3);
    assert(other>=(unsigned)sizes[i]/4-5);      /* order unchanged elsewhere */
  }
  return 0;
}
