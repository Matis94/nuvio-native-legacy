/* Download order of the MP4 retry: a range the reader waits for must not sit
 * behind the whole read-ahead queue (video and audio far apart in one file). */
#include "../src/dts/dts_engine.c"
#include <assert.h>
#include <unistd.h>
static unsigned requests;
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
  *n=(long)(e-s+1); *t=INT64_C(1)<<31; *status=206;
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
int main(void) {
  dts_engine_set_http_workers(1);
  static const int sizes[]={64,128,256};
  split_refills(0);
  for(int i=0;i<3;i++)split_refills(sizes[i]);
  for(int i=0;i<3;i++) {
    unsigned retry=jump(sizes[i],1), other=jump(sizes[i],0);
    fprintf(stderr,"Buffer %d MiB: MP4 retry waited %u requests, other conversions %u.\n",
            sizes[i],retry,other);
    assert(retry<=3);
    assert(other>=(unsigned)sizes[i]/4-5);      /* order unchanged elsewhere */
  }
  return 0;
}
