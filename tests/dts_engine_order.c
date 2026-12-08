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
  char *data=calloc(1,*n); assert(data); return data;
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
int main(void) {
  dts_engine_set_http_workers(1);
  static const int sizes[]={64,128,256};
  for(int i=0;i<3;i++) {
    unsigned retry=jump(sizes[i],1), other=jump(sizes[i],0);
    fprintf(stderr,"Buffer %d MiB: MP4 retry waited %u requests, other conversions %u.\n",
            sizes[i],retry,other);
    assert(retry<=3);
    assert(other>=(unsigned)sizes[i]/4-5);      /* order unchanged elsewhere */
  }
  return 0;
}
